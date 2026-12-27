#include "milk/network/Link.hpp"

#include "Discovery.hpp"

#include <asio/buffer.hpp>
#include <asio/error.hpp>
#include <asio/error_code.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/address_v4.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/socket_base.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace milk::network
{
namespace
{
using namespace std::chrono_literals;
using ports::Endpoint;
using ports::LinkState;
using Tcp = asio::ip::tcp;
using Clock = std::chrono::steady_clock;

constexpr std::size_t kLengthBytes = 4;
constexpr std::size_t kMaxPayload = 16 * 1024;
constexpr std::size_t kMaxQueue = 64;
constexpr int kOperationsPerPoll = 16;

bool wouldBlock(asio::error_code error)
{
    return error == asio::error::would_block || error == asio::error::try_again;
}

// 每次打开房间都使用独立的执行环境。销毁时由 context 丢弃尚未派发的连接回调。
struct Channel
{
    asio::io_context context;
    Tcp::acceptor acceptor{context};
    Tcp::socket socket{context};
    Discovery discovery{context};
    Clock::time_point lastRead = Clock::now();
    Clock::time_point lastWrite = lastRead;

    std::deque<std::string> outgoing;
    std::size_t written = 0;
    std::string incoming = std::string(kLengthBytes, '\0');
    std::size_t filled = 0;
    bool isPayload = false;

    void enqueue(std::string frame)
    {
        const auto size = static_cast<std::uint32_t>(frame.size());
        frame.insert(0, kLengthBytes, '\0');
        for (std::size_t i = 0; i < kLengthBytes; ++i)
        {
            frame[kLengthBytes - 1 - i] = static_cast<char>((size >> (8 * i)) & 0xff);
        }
        outgoing.push_back(std::move(frame));
    }

    bool flush()
    {
        if (outgoing.empty() && Clock::now() - lastWrite >= 3s)
        {
            enqueue({});
        }
        for (int i = 0; i < kOperationsPerPoll && !outgoing.empty(); ++i)
        {
            auto& frame = outgoing.front();
            asio::error_code error;
            written += socket.write_some(asio::buffer(frame) + written, error);
            if (error)
            {
                return wouldBlock(error);
            }
            if (written == frame.size())
            {
                lastWrite = Clock::now();
                written = 0;
                outgoing.pop_front();
            }
        }
        return true;
    }

    bool complete(std::deque<std::string>& inbox)
    {
        filled = 0;
        if (!isPayload)
        {
            std::uint32_t length = 0;
            for (unsigned char byte : incoming)
            {
                length = (length << 8) | byte;
            }
            if (length > kMaxPayload)
            {
                return false;
            }
            if (length != 0)
            {
                isPayload = true;
                incoming.resize(length);
                return true;
            }
            // 零长度为传输心跳，不投递给上层。
        }
        else
        {
            inbox.push_back(std::move(incoming));
            incoming.resize(kLengthBytes);
            isPayload = false;
        }
        lastRead = Clock::now();
        return true;
    }

    LinkState read(std::deque<std::string>& inbox)
    {
        for (int i = 0; i < kOperationsPerPoll && inbox.size() < kMaxQueue; ++i)
        {
            asio::error_code error;
            filled += socket.read_some(asio::buffer(incoming) + filled, error);
            if (wouldBlock(error))
            {
                break;
            }
            if (error)
            {
                return error == asio::error::eof && !isPayload && filled == 0 ? LinkState::Closed
                                                                              : LinkState::Failed;
            }
            if (filled == incoming.size() && !complete(inbox))
            {
                return LinkState::Failed;
            }
        }
        return Clock::now() - lastRead > 15s ? LinkState::Failed : LinkState::Connected;
    }
};

class LanLink final : public ports::Link
{
public:
    void host(std::uint16_t port) override;
    void search(std::uint16_t port) override;
    void join(Endpoint endpoint) override;
    void close() override;
    void poll() override;
    LinkState state() const override
    {
        return mState;
    }
    Endpoint local() const override
    {
        return mLocal;
    }
    std::vector<Endpoint> rooms() const override;
    bool send(std::string frame) override;
    std::optional<std::string> receive() override;

private:
    bool begin(LinkState initial);
    void finish(LinkState state);
    void connected();
    void accept();

    LinkState mState = LinkState::Idle;
    Endpoint mLocal;
    std::optional<Channel> mChannel;
    std::deque<std::string> mInbox;
};

void LanLink::finish(LinkState state)
{
    mChannel.reset();
    mState = state;
}

void LanLink::close()
{
    finish(LinkState::Idle);
    mLocal = {};
    mInbox.clear();
}

bool LanLink::begin(LinkState initial)
{
    close();
    try
    {
        mChannel.emplace();
        mState = initial;
        return true;
    }
    catch (const std::system_error&)
    {
        finish(LinkState::Failed);
        return false;
    }
}

void LanLink::host(std::uint16_t port)
{
    if (!begin(LinkState::Hosting))
    {
        return;
    }
    auto& listener = mChannel->acceptor;
    asio::error_code error;
    listener.open(Tcp::v4(), error);
#ifndef _WIN32
    // 在 Unix 上允许上一局的连接仍在 TIME_WAIT 时立即重开同一房间。
    if (!error)
    {
        listener.set_option(asio::socket_base::reuse_address(true), error);
    }
#endif
    if (!error)
    {
        listener.bind({Tcp::v4(), port}, error);
    }
    if (!error)
    {
        listener.listen(1, error);
    }
    if (!error)
    {
        listener.non_blocking(true, error);
    }
    if (!error)
    {
        mLocal.port = listener.local_endpoint(error).port();
    }
    if (error)
    {
        finish(LinkState::Failed);
        return;
    }
    mLocal.ip = localAddress(mChannel->context);
    mChannel->discovery.listen(mLocal.port);
}

void LanLink::search(std::uint16_t port)
{
    if (begin(LinkState::Searching) && (!port || !mChannel->discovery.search(port)))
    {
        finish(LinkState::Failed);
    }
}

void LanLink::join(Endpoint endpoint)
{
    if (!begin(LinkState::Connecting))
    {
        return;
    }
    asio::error_code error;
    auto address = asio::ip::make_address_v4(endpoint.ip, error);
    if (error || !endpoint.port || address.is_unspecified() || address.is_multicast() ||
        address == asio::ip::address_v4::broadcast())
    {
        finish(LinkState::Failed);
        return;
    }
    mChannel->socket.async_connect({address, endpoint.port},
                                   [this](asio::error_code status)
                                   {
                                       // 回调仅更新状态，poll 返回后才能销毁执行环境。
                                       mState = status ? LinkState::Failed : LinkState::Connected;
                                   });
}

void LanLink::connected()
{
    auto& socket = mChannel->socket;
    asio::error_code error;
    socket.non_blocking(true, error);
    if (error)
    {
        finish(LinkState::Failed);
        return;
    }
    socket.set_option(Tcp::no_delay(true), error);
    const auto here = socket.local_endpoint(error);
    if (!error)
    {
        mLocal = {here.address().to_string(), here.port()};
    }
    mChannel->lastWrite = mChannel->lastRead = Clock::now();
    mState = LinkState::Connected;
}

void LanLink::accept()
{
    asio::error_code error;
    auto& listener = mChannel->acceptor;
    listener.accept(mChannel->socket, error);
    if (wouldBlock(error))
    {
        return;
    }
    if (error)
    {
        finish(LinkState::Failed);
        return;
    }
    listener.close(error);
    mChannel->discovery.close();
    connected();
}

void LanLink::poll()
{
    if (mState == LinkState::Searching || mState == LinkState::Hosting)
    {
        mChannel->discovery.poll();
        if (mState == LinkState::Hosting)
        {
            accept();
        }
        return;
    }
    if (mState == LinkState::Connecting)
    {
        mChannel->context.poll_one();
        if (mState == LinkState::Connected)
        {
            connected();
        }
        else if (mState == LinkState::Failed || Clock::now() - mChannel->lastRead > 6s)
        {
            finish(LinkState::Failed);
        }
        return;
    }
    if (mState == LinkState::Connected)
    {
        const auto state = mChannel->read(mInbox);
        if (state != LinkState::Connected)
        {
            finish(state);
        }
        else if (!mChannel->flush())
        {
            finish(LinkState::Failed);
        }
    }
}

std::vector<Endpoint> LanLink::rooms() const
{
    return mChannel ? mChannel->discovery.rooms() : std::vector<Endpoint>{};
}

bool LanLink::send(std::string frame)
{
    if (mState != LinkState::Connected || frame.empty() || frame.size() > kMaxPayload ||
        mChannel->outgoing.size() >= kMaxQueue)
    {
        return false;
    }
    mChannel->enqueue(std::move(frame));
    return true;
}

std::optional<std::string> LanLink::receive()
{
    if (mInbox.empty())
    {
        return std::nullopt;
    }
    auto frame = std::move(mInbox.front());
    mInbox.pop_front();
    return frame;
}
} // namespace

std::unique_ptr<ports::Link> makeLink()
{
    return std::make_unique<LanLink>();
}
} // namespace milk::network

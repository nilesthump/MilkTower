#include "Discovery.hpp"

#include <asio/buffer.hpp>
#include <asio/error_code.hpp>
#include <asio/ip/address_v4.hpp>
#include <asio/socket_base.hpp>

#include <algorithm>
#include <array>
#include <string_view>

namespace milk::network
{
namespace
{
using Udp = asio::ip::udp;
using Address = asio::ip::address_v4;
using namespace std::chrono_literals;
constexpr std::string_view kProbe = "MilkTower/1?";
constexpr std::string_view kReply = "MilkTower/1!";
constexpr std::size_t kMaxRooms = 32;
constexpr int kDatagramsPerPoll = 8;
} // namespace

std::string localAddress(asio::io_context& context)
{
    // UDP connect 只让内核选择本地路由和地址，不发送数据。
    asio::error_code error;
    Udp::socket route(context);
    route.open(Udp::v4(), error);
    if (!error)
    {
        route.set_option(asio::socket_base::broadcast(true), error);
    }
    if (!error)
    {
        route.connect({Address::broadcast(), 1}, error);
    }
    if (error)
    {
        return {};
    }
    const auto address = route.local_endpoint(error).address();
    return error || address.is_unspecified() || address.is_loopback() ? std::string{}
                                                                      : address.to_string();
}

Discovery::Discovery(asio::io_context& context)
    : mSocket(context)
{
}

void Discovery::listen(std::uint16_t port)
{
    mIsHosting = true;
    mPort = port;
    asio::error_code error;
    mSocket.open(Udp::v4(), error);
    if (!error)
    {
        mSocket.bind({Udp::v4(), port}, error);
    }
    if (!error)
    {
        mSocket.non_blocking(true, error);
    }
    // UDP 发现不可用时，房主仍然可以接收手动连接。
    if (error)
    {
        close();
    }
}

bool Discovery::search(std::uint16_t port)
{
    mPort = port;
    asio::error_code error;
    mSocket.open(Udp::v4(), error);
    if (!error)
    {
        mSocket.bind({Udp::v4(), 0}, error);
    }
    if (!error)
    {
        mSocket.set_option(asio::socket_base::broadcast(true), error);
    }
    if (!error)
    {
        mSocket.non_blocking(true, error);
    }
    return !error;
}

void Discovery::poll()
{
    if (!mSocket.is_open())
    {
        return;
    }
    asio::error_code error;
    const auto now = Clock::now();
    if (!mIsHosting && now >= mNextProbe)
    {
        mNextProbe = now + 1s;
        mSocket.send_to(asio::buffer(kProbe), {Address::broadcast(), mPort}, 0, error);
        mSocket.send_to(asio::buffer(kProbe), {Address::loopback(), mPort}, 0, error);
        std::erase_if(mRooms,
                      [&](const Room& room)
                      {
                          return now - room.seen > 4s;
                      });
    }
    std::array<char, 64> bytes{};
    for (int i = 0; i < kDatagramsPerPoll; ++i)
    {
        Udp::endpoint sender;
        const auto size = mSocket.receive_from(asio::buffer(bytes), sender, 0, error);
        if (error)
        {
            break;
        }
        const std::string_view packet(bytes.data(), size);
        if (mIsHosting && packet == kProbe)
        {
            mSocket.send_to(asio::buffer(kReply), sender, 0, error);
        }
        else if (!mIsHosting && packet == kReply && sender.port() == mPort)
        {
            remember(sender, now);
        }
    }
}

void Discovery::remember(const Udp::endpoint& sender, Clock::time_point now)
{
    ports::Endpoint endpoint{sender.address().to_string(), mPort};
    auto found = std::ranges::find(mRooms, endpoint, &Room::endpoint);
    if (found != mRooms.end())
    {
        found->seen = now;
    }
    else if (mRooms.size() < kMaxRooms)
    {
        mRooms.push_back({endpoint, now});
    }
}

void Discovery::close()
{
    asio::error_code ignored;
    mSocket.close(ignored);
    mRooms.clear();
}

std::vector<ports::Endpoint> Discovery::rooms() const
{
    std::vector<ports::Endpoint> result;
    for (const auto& room : mRooms)
    {
        result.push_back(room.endpoint);
    }
    return result;
}
} // namespace milk::network

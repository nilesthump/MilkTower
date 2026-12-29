#include "Discovery.hpp"

#include <asio/buffer.hpp>
#include <asio/error_code.hpp>
#include <asio/ip/address_v4.hpp>
#include <asio/socket_base.hpp>

#include <algorithm>
#include <array>
#include <random>
#include <string_view>

namespace milk::network
{
namespace
{
using Udp = asio::ip::udp;
using Address = asio::ip::address_v4;
using namespace std::chrono_literals;
constexpr std::string_view kProbe = "MilkTower/3?";
constexpr std::string_view kReply = "MilkTower/3!";
constexpr std::string_view kFind = "MilkTower/3:find", kInvite = "MilkTower/3:invite",
                           kFull = "MilkTower/3:full";
constexpr std::uint16_t kInvitePort = 37622;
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
    : mSocket(context),
      mIdentity(std::to_string(std::random_device{}()))
{
}

void Discovery::listen(std::uint16_t port)
{
    mIsHosting = true;
    mFull = false;
    mPort = port;
    asio::error_code error;
    mSocket.open(Udp::v4(), error);
    if (!error)
    {
        mSocket.bind({Udp::v4(), port}, error);
        if (!error)
        {
            mSocket.set_option(asio::socket_base::broadcast(true), error);
        }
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
        mIsHosting = false;
        mSocket.bind({Udp::v4(), kInvitePort}, error);
        if (error)
        {
            mSocket.bind({Udp::v4(), 0}, error);
        }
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
    if (!mFull && now >= mNextProbe)
    {
        mNextProbe = now + 1s;
        const auto probe = std::string(mIsHosting ? kFind : kProbe) + " " + mIdentity;
        const auto port = mIsHosting ? kInvitePort : mPort;
        mSocket.send_to(asio::buffer(probe), {Address::broadcast(), port}, 0, error);
        mSocket.send_to(asio::buffer(probe), {Address::loopback(), port}, 0, error);
        for (auto& room : mRooms)
        {
            if (room.invitedUntil <= now)
            {
                room.endpoint.invited = false;
            }
        }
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
        const std::string_view frame(bytes.data(), size);
        const auto split = frame.find(' ');
        if (split == frame.npos || split + 1 == size || size - split > 11)
        {
            continue;
        }
        const auto packet = frame.substr(0, split);
        const auto identity = frame.substr(split + 1);
        if (identity.find_first_not_of("0123456789") != identity.npos)
        {
            continue;
        }
        if (mIsHosting && packet == kProbe)
        {
            mSocket.send_to(asio::buffer(std::string(mFull ? kFull : kReply) + " " + mIdentity),
                            sender,
                            0,
                            error);
            if (!mFull)
            {
                remember(sender, now, identity);
            }
        }
        else if (!mIsHosting && sender.port() == mPort)
        {
            if (packet == kFind)
            {
                mSocket.send_to(asio::buffer(std::string(kProbe) + " " + mIdentity),
                                sender,
                                0,
                                error);
            }
            else if (packet == kReply || packet == kInvite || packet == kFull)
            {
                remember(sender, now, identity, packet == kInvite, packet == kFull);
            }
        }
    }
}

void Discovery::invite(ports::Endpoint endpoint)
{
    if (!mIsHosting || mFull ||
        std::ranges::find(mRooms, endpoint, &Room::endpoint) == mRooms.end())
    {
        return;
    }
    asio::error_code error;
    auto ip = asio::ip::make_address_v4(endpoint.ip, error);
    if (!error)
    {
        mSocket.send_to(asio::buffer(std::string(kInvite) + " " + mIdentity),
                        {ip, endpoint.port},
                        0,
                        error);
    }
}
void Discovery::full()
{
    mFull = true;
    mRooms.clear();
}
void Discovery::remember(const Udp::endpoint& sender,
                         Clock::time_point now,
                         std::string_view identity,
                         bool invited,
                         bool full)
{
    ports::Endpoint endpoint{sender.address().to_string(), sender.port(), invited, full};
    auto found = std::ranges::find_if(mRooms,
                                      [&](const Room& r)
                                      {
                                          return r.identity == identity ||
                                                 (r.endpoint.ip == endpoint.ip &&
                                                  r.endpoint.port == endpoint.port);
                                      });
    if (found != mRooms.end())
    {
        if (found->identity != identity)
        {
            *found = {endpoint, now, now + 10s, std::string(identity)};
            return;
        }
        if (sender.address().is_loopback())
        {
            found->endpoint.ip = endpoint.ip;
        }
        found->seen = now;
        found->endpoint.full = full;
        if (full || invited)
        {
            found->endpoint.invited = invited;
            found->invitedUntil = now + 10s;
        }
    }
    else if (mRooms.size() < kMaxRooms)
    {
        mRooms.push_back({endpoint, now, now + 10s, std::string(identity)});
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

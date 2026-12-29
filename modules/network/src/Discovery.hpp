#pragma once

#include "milk/ports/Link.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/udp.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace milk::network
{
// 房主使用游戏端口。仅在加入页监听邀请，接受后才发起 TCP 连接。
class Discovery
{
public:
    explicit Discovery(asio::io_context& context);

    void listen(std::uint16_t port);
    bool search(std::uint16_t port);
    void poll();
    void invite(ports::Endpoint endpoint);
    void full();
    void close();
    [[nodiscard]] std::vector<ports::Endpoint> rooms() const;

private:
    using Clock = std::chrono::steady_clock;
    struct Room
    {
        ports::Endpoint endpoint;
        Clock::time_point seen, invitedUntil{};
        std::string identity;
    };

    void remember(const asio::ip::udp::endpoint& sender,
                  Clock::time_point now,
                  std::string_view identity,
                  bool invited = false,
                  bool full = false);
    asio::ip::udp::socket mSocket;
    std::string mIdentity;
    std::uint16_t mPort = 0;
    bool mFull = false;
    bool mIsHosting = false;
    Clock::time_point mNextProbe{};
    std::vector<Room> mRooms;
};

std::string localAddress(asio::io_context& context);
} // namespace milk::network

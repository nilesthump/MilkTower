#pragma once

#include "milk/ports/Link.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/udp.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace milk::network
{
// 搜索端使用临时源端口，房主用与 TCP 相同的端口号应答。
class Discovery
{
public:
    explicit Discovery(asio::io_context& context);

    void listen(std::uint16_t port);
    bool search(std::uint16_t port);
    void poll();
    void close();
    [[nodiscard]] std::vector<ports::Endpoint> rooms() const;

private:
    using Clock = std::chrono::steady_clock;
    struct Room
    {
        ports::Endpoint endpoint;
        Clock::time_point seen;
    };

    void remember(const asio::ip::udp::endpoint& sender, Clock::time_point now);
    asio::ip::udp::socket mSocket;
    std::uint16_t mPort = 0;
    bool mIsHosting = false;
    Clock::time_point mNextProbe{};
    std::vector<Room> mRooms;
};

std::string localAddress(asio::io_context& context);
} // namespace milk::network

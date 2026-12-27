#pragma once

#include "milk/ports/Link.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace milk::ports
{
enum class Message : std::uint32_t
{
    Hello = 1,
    Welcome,
    Ready,
    Start,
    Request,
    Commit,
    Reject,
    Incompatible
};

enum class Choice : std::uint32_t
{
    Empty,
    Route,
    Play,
    Pass,
    End,
    Undo,
    Confirm,
    Take,
    Skip
};

struct Intent
{
    Choice choice = Choice::Empty;
    std::uint32_t object = 0;
    std::uint32_t target = 0;
    bool operator==(const Intent&) const = default;
};

struct Packet
{
    Message kind = Message::Hello;
    std::uint64_t session = 0;
    std::uint64_t sequence = 0;
    std::uint64_t revision = 0;
    std::uint64_t window = 0;
    std::uint64_t checksum = 0;
    std::uint32_t seat = 0;
    Intent intent{};
    bool operator==(const Packet&) const = default;
};

// 网络装配点同时注入传输和编解码，应用层不引用协议或套接字类型。
struct Channel
{
    std::unique_ptr<Link> link;
    std::string (*encode)(const Packet&) = nullptr;
    std::optional<Packet> (*decode)(std::string_view) = nullptr;
};
} // namespace milk::ports

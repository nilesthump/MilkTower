#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace milk::ports
{
enum class LinkState
{
    Idle,
    Hosting,
    Searching,
    Connecting,
    Connected,
    Closed,
    Failed
};

struct Endpoint
{
    std::string ip;
    std::uint16_t port = 0;
    bool invited = false, full = false;
    bool operator==(const Endpoint&) const = default;
};

/// 一条房主与客机之间的连接。所有入口只在同一线程调用，poll 非阻塞地推进收发。
/// host、search、join 会关闭上一条连接。未调用这些入口时不监听端口。
class ILink
{
public:
    virtual ~ILink() = default;
    virtual void host(std::uint16_t port) = 0;
    virtual void search(std::uint16_t port) = 0;
    virtual void join(Endpoint endpoint) = 0;
    virtual void invite(Endpoint) {}
    virtual void close() = 0;
    virtual void poll() = 0;
    [[nodiscard]] virtual LinkState state() const = 0;
    [[nodiscard]] virtual Endpoint local() const = 0;
    [[nodiscard]] virtual std::vector<Endpoint> rooms() const = 0;

    /// 只接受 1 到 16384 字节的完整消息。返回 true 表示进入本地发送队列。
    virtual bool send(std::string frame) = 0;
    /// 每次最多取一条完整消息。没有可读消息时返回空值。
    [[nodiscard]] virtual std::optional<std::string> receive() = 0;
};
} // namespace milk::ports

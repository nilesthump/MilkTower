#pragma once

#include "milk/application/Run.hpp"
#include "milk/ports/Channel.hpp"

#include <array>
#include <functional>

namespace milk::application
{
enum class RoomPhase
{
    Offline,
    Menu,
    Hosting,
    Search,
    Connecting,
    Lobby,
    Active,
    Lost
};

// 固定两席，连接绑定第 2 席。只有房主能把意图转成带顺序号的提交。
class Room
{
public:
    using Apply = std::function<bool(std::size_t, ports::Intent)>;

    explicit Room(ports::Channel channel = {});
    void open();
    void host(std::uint16_t port, std::uint64_t seed, std::uint32_t avatar, std::uint64_t rules);
    void search(std::uint16_t port);
    void join(ports::Endpoint endpoint, std::uint32_t avatar, std::uint64_t rules);
    void ready();
    void begin();
    void leave();
    bool submit(ports::Intent action, const Run& run, const Apply& apply);
    bool poll(bool canDeliver, const Run& run, const Apply& apply);

    [[nodiscard]] RoomPhase phase() const;
    [[nodiscard]] std::size_t seat() const;
    [[nodiscard]] bool waiting() const;
    [[nodiscard]] bool readyToStart() const;
    [[nodiscard]] bool confirmed(std::size_t seat) const;
    [[nodiscard]] const std::string& notice() const;
    [[nodiscard]] const std::vector<ports::Endpoint>& rooms() const;
    [[nodiscard]] ports::Endpoint local() const;
    [[nodiscard]] std::uint64_t seed() const;
    [[nodiscard]] std::array<std::size_t, 2> avatars() const;

private:
    void lose(std::string reason);
    bool send(ports::Packet packet);
    void receive(ports::Packet packet, const Run& run, const Apply& apply);
    void handshake(ports::Packet packet);
    bool commit(std::size_t seat, ports::Intent intent, const Apply& apply);
    bool authorize(ports::Packet request, const Run& run, const Apply& apply);
    std::uint64_t checksum(const Run& run) const;

    ports::Channel mChannel;
    RoomPhase mPhase = RoomPhase::Offline;
    std::size_t mSeat = 0;
    std::uint64_t mRules = 0;
    std::uint64_t mSession = 0;
    std::uint64_t mRevision = 0;
    std::uint64_t mSequence = 0;
    std::array<std::size_t, 2> mAvatars{};
    std::array<bool, 2> mConfirmed{};
    bool mReady = false;
    bool mHello = false;
    bool mWaiting = false;
    std::string mNotice;
    std::vector<ports::Endpoint> mRooms;
    std::optional<ports::Packet> mLastRequest;
    ports::Packet mLastReply{};
};

/// 内容一致性校验不含种子和单人/双人选项，二者由房主统一指定。
std::uint64_t rulesChecksum(const RunSetup& setup);
std::uint64_t runChecksum(const Run& run);
} // namespace milk::application

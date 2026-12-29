#pragma once

#include "milk/application/Archive.hpp"
#include "milk/application/Portraits.hpp"
#include "milk/ports/Channel.hpp"

#include <array>
#include <chrono>
#include <functional>

namespace milk::application
{
// 数值字段只有在序列化和通道边界展开。跳号校正、请求去重和共享资源各有独立序列。
struct SessionId
{
    std::uint64_t value = 0;
    bool operator==(const SessionId&) const = default;
};
struct CommandId
{
    std::uint64_t value = 0;
};
struct Revision
{
    std::uint64_t value = 0;
    bool operator==(const Revision&) const = default;
    explicit operator bool() const
    {
        return value != 0;
    }
};
struct ResourceRevision
{
    std::uint64_t value = 0;
};
struct RunId
{
    std::string value;
};
struct BranchOrigin
{
    RunId run;
    Revision revision;
};
enum class RoomPhase
{
    Offline,
    Menu,
    Hosting,
    Search,
    Connecting,
    Lobby,
    Active,
    Lost,
    Recovering
};

struct PartyDraft
{
    std::vector<std::size_t> avatars;
    std::vector<std::uint32_t> styles;
    bool continuing = false;
};
// 固定两席，连接绑定第 2 席。只有房主能把意图转成带顺序号的提交。
class Room
{
public:
    using Apply = std::function<bool(std::size_t, ports::Intent)>;

    explicit Room(ports::Channel channel = {});
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    void setClock(Clock clock);
    [[nodiscard]] std::chrono::steady_clock::time_point now() const;
    void open();
    void host(std::uint16_t port, std::uint64_t seed, std::uint32_t avatar, std::uint64_t rules);
    void search(std::uint16_t port);
    void join(ports::Endpoint endpoint, std::uint32_t avatar, std::uint64_t rules);
    void invite(std::size_t index);
    void prepare(PartyDraft draft);
    const PartyDraft& draft() const;
    void pick(std::size_t actor, std::size_t avatar, std::uint32_t style, const RunSetup& rules);
    void ready();
    void begin(const Run& run, BranchOrigin parent = {});
    [[nodiscard]] const BranchOrigin& parent() const;
    void events(std::string data);
    std::string takeEvents();
    std::uint64_t revision() const;
    [[nodiscard]] SessionId session() const;
    bool blocked() const;
    void durable(std::uint64_t revision, bool node);
    using Install = std::function<bool(std::string_view, std::uint64_t)>;
    void catalog(std::string package, Install install);
    using SaveArt = std::function<bool(const Portraits&)>;
    void art(Portraits data, SaveArt save);
    [[nodiscard]] std::shared_ptr<const Portraits> pictures() const;
    void leave();
    void reconnect();
    void stopWaiting();
    [[nodiscard]] bool canReconnect() const;
    bool submit(ports::Intent action, const Run& run, const Apply& apply, std::size_t actor = 0);
    bool poll(bool canDeliver,
              Run& run,
              const RunSetup& setup,
              const Apply& apply,
              const std::function<void()>& before);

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
    void receive(ports::Packet packet, Run& run, const RunSetup& setup, const Apply& apply);
    void replicate(ports::Packet packet, Run& run, const RunSetup& setup);
    void baseline(const Run& run, ports::Message message);
    void release();
    void acceptGuest(std::uint32_t avatar);
    void fragment(ports::Packet& packet);
    void handshake(ports::Packet packet, const RunSetup& setup);
    void updateDraft(ports::Packet packet, const RunSetup& setup);
    void publishDraft();
    PartyDraft mDraft;
    std::uint64_t mDraftRevision = 0;
    bool commit(std::size_t seat, ports::Intent intent, const Apply& apply);
    bool authorize(ports::Packet request, const Run& run, const Apply& apply);
    std::uint64_t checksum(const Run& run) const;

    Clock mClock = std::chrono::steady_clock::now;
    ports::Endpoint mLocal{};
    ports::Endpoint mHost{};
    std::string mTicket;
    bool mCanResume = false;
    std::chrono::steady_clock::time_point mWaitUntil{};
    BranchOrigin mParent;
    Records mBaseline;
    std::string mEvents;
    std::string mParts;
    std::string mPackage;
    Install mInstall;
    std::shared_ptr<const Portraits> mArt;
    SaveArt mSaveArt;
    bool offerContent(const ports::Packet& hello);
    bool installContent(const ports::Packet& packet);
    std::size_t mRequester = 0;
    std::size_t mTotal = 0;
    bool mCorrecting = false;
    bool mInstalling = false;
    Revision mBarrier{};
    Revision mStored{};
    Revision mPeerStored{};
    ResourceRevision mResource{};
    ports::Channel mChannel;
    RoomPhase mPhase = RoomPhase::Offline;
    std::size_t mSeat = 0;
    std::uint64_t mRules = 0;
    std::uint64_t mSeed = 0;
    SessionId mSession{};
    Revision mRevision{};
    CommandId mSequence{};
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
std::uint64_t legacyRunChecksum(const Run& run);
std::uint64_t runChecksum(const Run& run);
} // namespace milk::application

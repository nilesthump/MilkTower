#include "milk/application/Room.hpp"

#include <algorithm>
#include <utility>

namespace milk::application
{
namespace
{
using ports::Choice;
using ports::Intent;
using ports::LinkState;
using ports::Message;
using ports::Packet;

std::uint64_t window(const Run& run)
{
    // 同一轮内的独立选择可以交错到达。全局版本不能充当这两个动作的前置条件。
    const auto& state = run.state();
    std::uint64_t value = state.path.size() * 8 + static_cast<unsigned>(state.phase);
    if (state.phase == RunPhase::Battle)
    {
        value = value * 1099511628211ULL + run.battleState()->window;
    }
    return value;
}

bool allowed(const Run& run, std::size_t seat, Intent action)
{
    switch (action.choice)
    {
        case Choice::Route:
            return seat == 0 && !action.target && run.state().phase == RunPhase::Map;
        case Choice::Take:
        case Choice::Skip:
            return !action.target && run.state().phase == RunPhase::Reward &&
                   (action.choice == Choice::Take || !action.object);
        case Choice::Play:
            return run.state().phase == RunPhase::Battle && action.object;
        case Choice::Confirm:
            return run.state().phase == RunPhase::Battle &&
                   run.battleState()->phase == battle::Phase::Grace && !action.object &&
                   !action.target;
        case Choice::Pass:
        case Choice::End:
        case Choice::Undo:
            return run.state().phase == RunPhase::Battle && !action.object && !action.target;
        case Choice::Empty:
            return false;
    }
    return false;
}
} // namespace

Room::Room(ports::Channel channel)
    : mChannel(std::move(channel))
{
}

void Room::leave()
{
    if (mChannel.link)
    {
        mChannel.link->close();
    }
    *this = Room(std::move(mChannel));
}

void Room::open()
{
    leave();
    mPhase = RoomPhase::Menu;
    if (!mChannel.link || !mChannel.encode || !mChannel.decode)
    {
        lose("当前客户端不支持联机");
    }
}

void Room::host(std::uint16_t port, std::uint64_t seed, std::uint32_t avatar, std::uint64_t rules)
{
    open();
    if (mPhase != RoomPhase::Menu)
    {
        return;
    }
    mSession = seed ? seed : 1;
    mAvatars[0] = avatar;
    mRules = rules;
    mPhase = RoomPhase::Hosting;
    mChannel.link->host(port);
}

void Room::search(std::uint16_t port)
{
    open();
    if (mPhase == RoomPhase::Menu)
    {
        mPhase = RoomPhase::Search;
        mChannel.link->search(port);
    }
}

void Room::join(ports::Endpoint endpoint, std::uint32_t avatar, std::uint64_t rules)
{
    open();
    if (mPhase != RoomPhase::Menu)
    {
        return;
    }
    mPhase = RoomPhase::Connecting;
    mSeat = 1;
    mAvatars[1] = avatar;
    mRules = rules;
    mChannel.link->join(std::move(endpoint));
}

void Room::lose(std::string reason)
{
    mPhase = RoomPhase::Lost;
    mWaiting = false;
    mNotice = std::move(reason);
    if (mChannel.link)
    {
        mChannel.link->close();
    }
}

bool Room::send(Packet packet)
{
    if (mChannel.link->send(mChannel.encode(packet)))
    {
        return true;
    }
    lose("连接已断开");
    return false;
}

void Room::ready()
{
    if (mPhase == RoomPhase::Lobby && mSeat == 1 && !mReady)
    {
        mReady = send({Message::Ready, mSession});
    }
}

void Room::begin()
{
    if (mPhase == RoomPhase::Lobby && !mSeat && mReady && send({Message::Start, mSession}))
    {
        mPhase = RoomPhase::Active;
    }
}

void Room::handshake(Packet p)
{
    constexpr unsigned kHeroes = 5;
    if (p.kind == Message::Incompatible ||
        ((p.kind == Message::Hello || p.kind == Message::Welcome) && p.checksum != mRules))
    {
        // 双方先交换规则摘要，禁止在内容不同的目录上开始重放。
        lose("规则或卡牌目录不一致");
        return;
    }
    if (mPhase == RoomPhase::Hosting && p.kind == Message::Hello && p.intent.object < kHeroes &&
        !p.session)
    {
        mAvatars[1] = p.intent.object;
        mPhase = RoomPhase::Lobby;
        send({Message::Welcome,
              mSession,
              0,
              0,
              0,
              mRules,
              0,
              {Choice::Empty, static_cast<unsigned>(mAvatars[0])}});
        return;
    }
    if (mPhase == RoomPhase::Connecting && p.kind == Message::Welcome &&
        p.intent.object < kHeroes && p.session)
    {
        mSession = p.session;
        mAvatars[0] = p.intent.object;
        mPhase = RoomPhase::Lobby;
        return;
    }
    if (mPhase == RoomPhase::Lobby && p.session == mSession)
    {
        if (!mSeat && p.kind == Message::Ready)
        {
            mReady = true;
            return;
        }
        if (mSeat && p.kind == Message::Start && mReady)
        {
            mPhase = RoomPhase::Active;
            return;
        }
    }
    lose("房间握手失败");
}

bool Room::commit(std::size_t seat, Intent intent, const Apply& apply)
{
    if (intent.choice == Choice::Confirm)
    {
        if (mConfirmed[seat])
        {
            return false;
        }
        if (!mConfirmed[1 - seat])
        {
            mConfirmed[seat] = true;
            return true;
        }
    }
    if (!apply(seat, intent))
    {
        return false;
    }
    mConfirmed = {};
    return true;
}

std::uint64_t Room::checksum(const Run& run) const
{
    return (runChecksum(run) * 4) ^ (mConfirmed[0] ? 1ULL : 0ULL) ^ (mConfirmed[1] ? 2ULL : 0ULL);
}

bool Room::authorize(Packet request, const Run& run, const Apply& apply)
{
    const auto seat = request.seat;
    const bool accepted = request.window == window(run) && allowed(run, seat, request.intent) &&
                          commit(seat, request.intent, apply);
    if (!accepted && !seat)
    {
        mNotice = "当前操作不可用";
        return false;
    }
    request.kind = accepted ? Message::Commit : Message::Reject;
    request.revision = accepted ? ++mRevision : mRevision;
    request.checksum = checksum(run);
    if (seat)
    {
        mLastReply = request;
    }
    mNotice.clear();
    return send(request) && accepted;
}

bool Room::submit(Intent intent, const Run& run, const Apply& apply)
{
    if (mPhase != RoomPhase::Active || mWaiting || !allowed(run, mSeat, intent))
    {
        return false;
    }
    Packet request{Message::Request,
                   mSession,
                   0,
                   mRevision,
                   window(run),
                   0,
                   static_cast<unsigned>(mSeat),
                   intent};
    if (!mSeat)
    {
        return authorize(request, run, apply);
    }
    request.sequence = ++mSequence;
    mLastRequest = request;
    mNotice.clear();
    mWaiting = send(request);
    return mWaiting;
}

void Room::receive(Packet p, const Run& run, const Apply& apply)
{
    if (mPhase != RoomPhase::Active)
    {
        handshake(p);
        return;
    }
    if (p.session != mSession)
    {
        lose("会话不一致");
        return;
    }
    if (!mSeat)
    {
        if (p.kind != Message::Request || p.seat != 1 || !p.sequence || p.revision > mRevision)
        {
            lose("无效的操作来源");
            return;
        }
        if (mLastRequest && *mLastRequest == p)
        {
            send(mLastReply);
            return;
        }
        if (p.sequence != mSequence + 1)
        {
            lose("操作序号不连续");
            return;
        }
        mLastRequest = p;
        mSequence = p.sequence;
        authorize(p, run, apply);
        return;
    }
    if (p.kind != Message::Commit && p.kind != Message::Reject)
    {
        lose("无效的结算消息");
        return;
    }
    if (p.kind == Message::Commit && p.revision <= mRevision)
    {
        return;
    }
    if (p.seat)
    {
        if (!mWaiting || !mLastRequest || p.sequence != mSequence ||
            p.intent != mLastRequest->intent)
        {
            lose("操作确认不匹配");
            return;
        }
        mWaiting = false;
    }
    if (p.kind == Message::Reject)
    {
        if (!p.seat || p.revision != mRevision || p.checksum != checksum(run))
        {
            lose("房间进度不一致");
            return;
        }
        mNotice = "操作已过期，请重新选择";
        return;
    }
    if (p.revision != mRevision + 1 || p.window != window(run) || !allowed(run, p.seat, p.intent) ||
        !commit(p.seat, p.intent, apply) || p.checksum != checksum(run))
    {
        lose("同步校验失败，请重新组队");
        return;
    }
    mNotice.clear();
    mRevision = p.revision;
}

bool Room::poll(bool canDeliver, const Run& run, const Apply& apply)
{
    if (mPhase == RoomPhase::Offline || mPhase == RoomPhase::Menu || mPhase == RoomPhase::Lost)
    {
        return false;
    }
    auto& link = *mChannel.link;
    link.poll();
    if (!canDeliver)
    {
        return false;
    }
    // 广播受限时保留手动直连入口。
    if (mPhase == RoomPhase::Search)
    {
        auto current = link.rooms();
        if (current == mRooms)
        {
            return false;
        }
        mRooms = std::move(current);
        return true;
    }
    if (link.state() == LinkState::Closed || link.state() == LinkState::Failed)
    {
        lose(mPhase == RoomPhase::Hosting ? "端口不可用或对方已退出"
                                          : "连接中断，请检查网络或房间地址");
        return true;
    }
    if (link.state() != LinkState::Connected)
    {
        return false;
    }
    if (mPhase == RoomPhase::Connecting && !mHello)
    {
        mHello = true;
        if (!send({Message::Hello,
                   0,
                   0,
                   0,
                   0,
                   mRules,
                   1,
                   {Choice::Empty, static_cast<unsigned>(mAvatars[1])}}))
        {
            return true;
        }
    }
    if (const auto bytes = link.receive())
    {
        const auto packet = mChannel.decode(*bytes);
        if (!packet)
        {
            lose("联机版本不兼容");
            return true;
        }
        receive(*packet, run, apply);
        return true;
    }
    return false;
}

RoomPhase Room::phase() const
{
    return mPhase;
}
std::size_t Room::seat() const
{
    return mSeat;
}
bool Room::waiting() const
{
    return mWaiting;
}
bool Room::readyToStart() const
{
    return mReady;
}
bool Room::confirmed(std::size_t seat) const
{
    return mConfirmed.at(seat);
}
const std::string& Room::notice() const
{
    return mNotice;
}
const std::vector<ports::Endpoint>& Room::rooms() const
{
    return mRooms;
}
ports::Endpoint Room::local() const
{
    return mChannel.link ? mChannel.link->local() : ports::Endpoint{};
}
std::uint64_t Room::seed() const
{
    return mSession;
}
std::array<std::size_t, 2> Room::avatars() const
{
    return mAvatars;
}
} // namespace milk::application

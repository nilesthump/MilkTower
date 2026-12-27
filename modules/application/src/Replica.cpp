#include "milk/application/Room.hpp"
#include "milk/ports/Fields.hpp"

#include <utility>

namespace milk::application
{
using ports::Message;
using ports::Packet;
void Room::events(std::string data)
{
    mEvents = std::move(data);
}
std::string Room::takeEvents()
{
    return std::exchange(mEvents, {});
}
std::uint64_t Room::revision() const
{
    return mRevision.value;
}
bool Room::blocked() const
{
    return mCorrecting || mBarrier.value != 0;
}
void Room::durable(std::uint64_t revision, bool node)
{
    if (mPhase != RoomPhase::Active)
    {
        return;
    }
    if (mSeat)
    {
        Packet ack{Message::Stored, mSession.value};
        ack.revision = revision;
        ack.flags = node ? 1 : 0;
        send(std::move(ack));
    }
    else if (node && revision == mBarrier.value)
    {
        mStored.value = revision;
        release();
    }
}
void Room::release()
{
    if (mBarrier && mBarrier == mStored && mBarrier == mPeerStored &&
        send({Message::Release, mSession.value, 0, mBarrier.value}))
    {
        mBarrier.value = 0;
    }
}
void Room::fragment(Packet& p)
{
    if (mParts.empty())
    {
        mTotal = p.revision;
    }
    if (p.sequence != mParts.size() || p.payload.empty() || mTotal != p.revision ||
        mTotal > 512 * 1024 || p.payload.size() + mParts.size() > mTotal)
    {
        lose("消息分片无效");
        return;
    }
    mParts += p.payload;
    if (mParts.size() != mTotal)
    {
        return;
    }
    auto decoded = mChannel.decode(mParts);
    mParts.clear();
    if (!decoded || decoded->kind == Message::Fragment)
    {
        lose("联机版本不兼容");
        return;
    }
    p = std::move(*decoded);
}
void Room::baseline(const Run& run, Message message)
{
    mBaseline = RunArchive::capture(run);
    Packet p{message, mSession.value, mSequence.value, mRevision.value, 0, checksum(run)};
    p.flags = (mConfirmed[0] ? 1 : 0) | (mConfirmed[1] ? 2 : 0) | (mBarrier.value ? 4 : 0);
    p.payload =
        ports::pack(mParent.run.value, mParent.revision.value, RunArchive::encode(mBaseline));
    p.resource = mResource.value;
    send(std::move(p));
}
void Room::replicate(Packet p, Run& run, const RunSetup& setup)
{
    const bool full = p.kind == Message::Baseline || p.kind == Message::Start;
    if (!full && p.kind != Message::Commit && p.kind != Message::Reject)
    {
        lose("无效的结算消息");
        return;
    }
    if (!full && (mCorrecting || (p.kind == Message::Commit && p.revision <= mRevision.value)))
    {
        return;
    }
    if (!full && p.seat)
    {
        if (!mWaiting && p.sequence == mSequence.value)
        {
            return;
        }
        if (!mWaiting || !mLastRequest || p.sequence != mSequence.value ||
            p.intent != mLastRequest->intent)
        {
            lose("操作确认不匹配");
            return;
        }
        mWaiting = false;
    }
    if (p.kind == Message::Reject && p.seat && p.revision == mRevision.value &&
        p.checksum == checksum(run))
    {
        mNotice = "操作已过期，请重新选择";
        return;
    }
    auto retry = [&]
    {
        if (full)
        {
            lose("房间快照无效");
            return;
        }
        mCorrecting = send({Message::Resync, mSession.value});
    };
    if (!full && p.revision != mRevision.value + 1)
    {
        retry();
        return;
    }
    Records proposed = full ? Records{} : mBaseline;
    std::string diff, events;
    BranchOrigin parent;
    if (full)
    {
        if (!ports::unpack(p.payload, parent.run.value, parent.revision.value, diff) ||
            parent.run.value.size() > 100 || parent.revision.value > (1ULL << 60) ||
            parent.run.value.empty() != (parent.revision.value == 0) ||
            parent.run.value.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") !=
                std::string::npos)
        {
            retry();
            return;
        }
    }
    else if (!ports::unpack(p.payload, diff, events))
    {
        retry();
        return;
    }
    if (!RunArchive::merge(proposed, diff))
    {
        retry();
        return;
    }
    auto candidate = RunArchive::restore(setup, proposed);
    if (!candidate || ((runChecksum(*candidate) * 4) ^ (p.flags & 3)) != p.checksum)
    {
        retry();
        return;
    }
    mConfirmed = {(p.flags & 1) != 0, (p.flags & 2) != 0};
    mEvents = std::move(events);
    mBaseline = std::move(proposed);
    run = std::move(*candidate);
    mBarrier.value = (p.flags & 4) ? p.revision : 0;
    mResource.value = p.resource;
    mRevision.value = p.revision;
    if (full)
    {
        mParent = std::move(parent);
        mWaiting = false;
        mCorrecting = false;
        mSequence.value = p.sequence;
    }
    mPhase = RoomPhase::Active;
    mNotice.clear();
}
} // namespace milk::application

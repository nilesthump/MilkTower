#include "milk/application/Progress.hpp"
#include "milk/ports/Fields.hpp"

#include <chrono>
#include <utility>

namespace milk::application
{
namespace
{
using ports::Checkpoint;
using ports::Level;
std::string branch()
{
    return "run-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) +
           "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
}
ports::Package rules(std::string bytes)
{
    const auto checksum = ports::digest(bytes);
    return {"tower", checksum, checksum, std::move(bytes)};
}
} // namespace

void Progress::attach(std::unique_ptr<ports::IStore> store, std::string data)
{
    mStore = std::move(store);
    mPackage = rules(std::move(data));
    auto read = mStore->restore().get();
    if (read.ok())
    {
        mLatest = std::move(read.checkpoint);
    }
    else if (read.status != ports::Status::NotFound)
    {
        mError = read.detail;
    }
}

void Progress::reset()
{
    mSession = {};
    mSavingExit = false;
    mMemory = {};
    mLast = mTurn = mRound = mRoomRevision = mNodeStep = mPath = mBarrier = 0;
    mPhase = RunPhase::Map;
    mError.clear();
    mFailure.reset();
}

bool Progress::install(std::string data)
{
    auto package = rules(std::move(data));
    if (!mStore || !mStore->install(package).get().ok())
    {
        return false;
    }
    mPackage = std::move(package);
    return true;
}

bool Progress::adopt(const Checkpoint& checkpoint)
{
    if (!mStore || checkpoint.packages.size() != 1)
    {
        return false;
    }
    auto child = mStore->fork(checkpoint.runId, branch(), checkpoint.level).get();
    if (!child.ok())
    {
        mError = child.detail;
        return false;
    }
    reset();
    mPackage = checkpoint.packages.front();
    mMemory = std::move(child.checkpoint);
    mMemory.checkpointId.clear();
    return true;
}

void Progress::queue(Checkpoint value, SessionId session, std::uint64_t confirmed)
{
    auto result = mStore->save(value);
    mPending.push_back({std::move(value), session, confirmed, std::move(result)});
}
BranchOrigin Progress::origin() const
{
    return {{mMemory.runId}, {mMemory.revision}};
}
void Progress::takeOver()
{
    auto source = origin();
    reset();
    if (!source.run.value.empty())
    {
        mMemory.parentRunId = std::move(source.run.value);
        mMemory.parentRevision = source.revision.value;
        mMemory.revision = source.revision.value;
    }
}
void Progress::observe(const Run& run, Room& room, bool force)
{
    if (!mStore || blocked())
    {
        return;
    }
    // 房主可能在提交后广播时才发现断线。保留已提交版本，供重连、另开分支或保存退出。
    const bool online = room.phase() == RoomPhase::Active || room.canReconnect();
    if (!online && room.phase() != RoomPhase::Offline)
    {
        return;
    }
    const auto& state = run.state();
    if (!online && !run.completed() && state.path.empty() && mMemory.runId.empty() &&
        !run.economy().enabled)
    {
        return;
    }
    if (online && mSession != room.session())
    {
        reset();
        mSession = room.session();
        mMemory.parentRunId = room.parent().run.value;
        mMemory.parentRevision = room.parent().revision.value;
    }
    const auto checksum = runChecksum(run);
    const auto* fight = run.battleState();
    const auto turn = fight ? fight->turn : 0;
    const auto round = fight ? fight->round : 0;
    if (!force && mLast == checksum && (!online || mRoomRevision == room.revision()))
    {
        return;
    }
    const bool node = (online && room.blocked() && state.phase == RunPhase::Map) ||
                      (state.phase == RunPhase::Map && run.completed() &&
                       (mPath != run.completed() || mPhase != state.phase)) ||
                      state.phase == RunPhase::Defeat || state.phase == RunPhase::Victory;
    const auto* location = state.path.empty() ? nullptr : run.findNode(state.path.back());
    const auto step = location ? location->refreshCount + location->storyStep : 0;
    const bool persist = (run.economy().enabled &&
                          (state.phase == RunPhase::Map || state.phase == RunPhase::Shop)) ||
                         node || force || mMemory.runId.empty() || mPhase != state.phase ||
                         mTurn != turn || mRound != round || step != mNodeStep;
    if (mMemory.runId.empty())
    {
        mMemory.runId = online ? "lan-" + std::to_string(mSession.value) : branch();
    }
    if (mMemory.mode.empty())
    {
        mMemory.mode = online && room.seat() && run.economy().enabled
                           ? "guest"
                           : (run.seats() > 1 ? "party" : "solo");
    }
    mMemory.level = node ? Level::L3 : Level::L2;
    mMemory.packages = {mPackage};
    mMemory.payload = ports::pack(checksum, RunArchive::encode(RunArchive::capture(run)));
    // 网络检查点按房主提交号编号，后台暂停写入不额外推进网络进度。
    if (online)
    {
        mMemory.revision = mMemory.parentRevision + room.revision() + 1;
    }
    else
    {
        ++mMemory.revision;
    }
    mLast = checksum;
    mPath = run.completed();
    mPhase = state.phase;
    mNodeStep = step;
    mTurn = turn;
    mRound = round;
    mRoomRevision = room.revision();
    if (persist)
    {
        if (node)
        {
            mBarrier = mMemory.revision;
        }
        queue(mMemory, mSession, mRoomRevision);
    }
}

bool Progress::poll(Room& room)
{
    using namespace std::chrono_literals;
    if (mPending.empty() || mPending.front().result.wait_for(0s) != std::future_status::ready)
    {
        return false;
    }
    auto pending = std::move(mPending.front());
    mPending.pop_front();
    auto result = pending.result.get();
    if (result.ok())
    {
        mLatest = pending.checkpoint;
    }
    if (pending.checkpoint.runId != mMemory.runId)
    {
        // 玩家可能已返回主菜单，仍需让“继续”入口看到刚写完的存档。
        return result.ok();
    }
    if (!result.ok())
    {
        mError = result.detail;
        mFailure = std::move(pending);
        return true;
    }
    const auto node = pending.checkpoint.level == Level::L3;
    if (node && mBarrier == pending.checkpoint.revision)
    {
        mBarrier = 0;
    }
    if (pending.session.value && room.session() == pending.session)
    {
        room.durable(pending.confirmed, node);
    }
    const bool exit = mSavingExit && pending.checkpoint.revision == mMemory.revision;
    if (exit)
    {
        mSavingExit = false;
    }
    mError.clear();
    mFailure.reset();
    return node || exit;
}
bool Progress::savingExit() const
{
    return mSavingExit;
}
bool Progress::saveForExit(bool exit)
{
    if (!mStore || mMemory.runId.empty() || mSavingExit)
    {
        return false;
    }
    mSavingExit = exit;
    mError.clear();
    mFailure.reset();
    queue(mMemory, mSession, mRoomRevision);
    return true;
}
void Progress::retry()
{
    if (!mFailure)
    {
        mError.clear();
        return;
    }
    queue(std::move(mFailure->checkpoint), mFailure->session, mFailure->confirmed);
    mFailure.reset();
    mError.clear();
}
std::optional<Checkpoint> Progress::latest() const
{
    return mLatest;
}
const std::string& Progress::package() const
{
    return mPackage.data;
}
bool Progress::blocked() const
{
    return mBarrier != 0;
}
const std::string& Progress::error() const
{
    return mError;
}
} // namespace milk::application

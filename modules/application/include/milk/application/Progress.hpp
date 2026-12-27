#pragma once
#include "milk/application/Room.hpp"
#include "milk/ports/Store.hpp"
#include <deque>
#include <future>
#include <memory>

namespace milk::application
{
/// 逻辑线程管理稳定边界，数据库工作线程拥有待写快照。
class Progress
{
public:
    void attach(std::unique_ptr<ports::IStore> store, std::string data);
    void reset();
    void observe(const Run& run, Room& room, bool force = false);
    bool poll(Room& room);
    void retry();
    bool saveForExit(bool exit = true);
    [[nodiscard]] BranchOrigin origin() const;
    void takeOver();
    [[nodiscard]] bool savingExit() const;
    bool install(std::string data);
    bool adopt(const ports::Checkpoint& checkpoint);
    [[nodiscard]] std::optional<ports::Checkpoint> latest() const;
    [[nodiscard]] const std::string& package() const;
    [[nodiscard]] bool blocked() const;
    [[nodiscard]] const std::string& error() const;

private:
    struct Write
    {
        ports::Checkpoint checkpoint;
        SessionId session;
        std::uint64_t confirmed;
        std::future<ports::Result> result;
    };
    void queue(ports::Checkpoint value, SessionId session, std::uint64_t confirmed);

    std::unique_ptr<ports::IStore> mStore;
    ports::Package mPackage;
    std::string mError;
    std::optional<ports::Checkpoint> mLatest;
    std::optional<Write> mFailure;
    std::deque<Write> mPending;
    ports::Checkpoint mMemory;
    std::uint64_t mLast = 0, mTurn = 0, mRound = 0, mRoomRevision = 0, mBarrier = 0, mNodeStep = 0;
    SessionId mSession{};
    std::size_t mPath = 0;
    bool mSavingExit = false;
    RunPhase mPhase = RunPhase::Map;
};
} // namespace milk::application

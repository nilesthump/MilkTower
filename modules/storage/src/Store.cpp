#include "milk/storage/Store.hpp"

#include "Database.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace milk::storage
{
class Store::Worker
{
public:
    using Task = std::packaged_task<Result(Database&)>;

    Worker(std::string path, std::uint32_t coreVersion)
        : mThread(
              [this, path = std::move(path), coreVersion]() mutable
              {
                  Database db(std::move(path), coreVersion);
                  run(db);
              })
    {
    }

    ~Worker()
    {
        {
            std::lock_guard lock(mMutex);
            mStopping = true;
        }
        mWake.notify_one();
        mThread.join();
    }

    template <typename Operation>
    std::future<Result> submit(Operation operation)
    {
        Task task(
            [operation = std::move(operation)](Database& db) mutable -> Result
            {
                try
                {
                    db.open();
                    return {Status::Ok, operation(db), {}};
                }
                catch (const Failure& failure)
                {
                    return {failure.status, {}, failure.detail};
                }
                catch (const std::exception& error)
                {
                    return {Status::IoError, {}, error.what()};
                }
            });

        auto result = task.get_future();
        {
            std::lock_guard lock(mMutex);
            if (mQueue.size() >= kMaxPending)
            {
                std::promise<Result> busy;
                busy.set_value({Status::Busy, {}, "存档队列已满"});
                return busy.get_future();
            }
            mQueue.push_back(std::move(task));
        }
        mWake.notify_one();
        return result;
    }

private:
    static constexpr std::size_t kMaxPending = 32;

    void run(Database& db)
    {
        while (true)
        {
            Task task;
            {
                std::unique_lock lock(mMutex);
                mWake.wait(lock,
                           [this]
                           {
                               return mStopping || !mQueue.empty();
                           });
                if (mQueue.empty())
                {
                    return;
                }
                task = std::move(mQueue.front());
                mQueue.pop_front();
            }
            task(db);
        }
    }

    std::mutex mMutex;
    std::condition_variable mWake;
    std::deque<Task> mQueue;
    bool mStopping = false;
    std::thread mThread;
};

Store::Store(std::string path, std::uint32_t coreVersion)
    : mWorker(std::make_unique<Worker>(std::move(path), coreVersion))
{
}

Store::~Store() = default;

std::future<Result> Store::save(Checkpoint checkpoint)
{
    return mWorker->submit(
        [checkpoint = std::move(checkpoint)](Database& db) mutable
        {
            return db.save(std::move(checkpoint));
        });
}

std::future<Result> Store::restore(std::string runId, std::optional<Level> level)
{
    return mWorker->submit(
        [runId = std::move(runId), level](Database& db)
        {
            return db.restore(runId, level);
        });
}

std::future<Result>
Store::fork(std::string parentRunId, std::string newRunId, std::optional<Level> level)
{
    return mWorker->submit(
        [parent = std::move(parentRunId), child = std::move(newRunId), level](Database& db)
        {
            return db.fork(parent, child, level);
        });
}

std::future<Result> Store::install(Package package)
{
    return mWorker->submit(
        [package = std::move(package)](Database& db)
        {
            db.install(package);
            return Checkpoint{};
        });
}
} // namespace milk::storage

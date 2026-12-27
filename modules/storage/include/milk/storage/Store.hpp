#pragma once

#include "milk/ports/Store.hpp"

#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>

namespace milk::storage
{
using ports::Checkpoint;
using ports::digest;
using ports::Level;
using ports::Package;
using ports::Result;
using ports::Status;

/// 单个后台线程按提交顺序独占 SQLite 连接。路径使用 UTF-8，析构前排空已接收的请求。
class Store final : public ports::IStore
{
public:
    explicit Store(std::string path, std::uint32_t coreVersion = 1);
    ~Store() override;
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    std::future<Result> save(Checkpoint checkpoint) override;
    std::future<Result> restore(std::string runId = {},
                                std::optional<Level> level = std::nullopt) override;
    std::future<Result> fork(std::string parentRunId,
                             std::string newRunId,
                             std::optional<Level> level = std::nullopt) override;
    std::future<Result> install(Package package) override;

private:
    class Worker;
    std::unique_ptr<Worker> mWorker;
};
} // namespace milk::storage

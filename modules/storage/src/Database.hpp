#pragma once

#include "milk/storage/Store.hpp"

#include <sqlite3.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace milk::storage
{
struct Failure
{
    Status status;
    std::string detail;
};

constexpr std::size_t kMaxSnapshotSize = 16 * 1024 * 1024;
std::string encode(const Checkpoint& checkpoint);
void decode(Checkpoint& checkpoint, std::string_view bytes);

// 仅限存档线程使用。异常在工作队列内转成 Result，退出事务作用域会自动回滚。
class Database
{
public:
    Database(std::string path, std::uint32_t coreVersion);
    void open();
    Checkpoint save(Checkpoint checkpoint);
    Checkpoint restore(const std::string& runId, std::optional<Level> level);
    Checkpoint
    fork(const std::string& parentRunId, const std::string& newRunId, std::optional<Level> level);
    void install(const Package& package);

private:
    Checkpoint read(const std::string& runId, std::optional<Level> level);
    void write(Checkpoint& checkpoint, bool createOnly);
    void checkCompatibility(const Checkpoint& checkpoint) const;

    std::string mPath;
    std::uint32_t mCoreVersion;
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> mConnection{nullptr, sqlite3_close_v2};
};
} // namespace milk::storage

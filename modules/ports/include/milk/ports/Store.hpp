#pragma once

#include <cstdint>
#include <future>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace milk::ports
{
// 跨平台内容校验使用原始字节的 FNV-1a 64 位值。只检查误配和损坏，不用于身份认证。
[[nodiscard]] inline std::string digest(std::string_view bytes)
{
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char byte : bytes)
    {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }

    std::string result(16, '0');
    for (auto it = result.rbegin(); it != result.rend(); ++it)
    {
        *it = "0123456789abcdef"[hash & 15];
        hash >>= 4;
    }
    return result;
}

// L1 只保留在逻辑线程的内存中，不能作为持久化回执。
enum class Level
{
    L2 = 2,
    L3 = 3
};

struct Package
{
    std::string id;
    std::string version;
    std::string digest;
    // 保存时可仅引用本机已有的同摘要版本。恢复成功时返回该版本的全部字节。
    std::string data;
};

struct Checkpoint
{
    std::string runId;
    std::uint64_t revision = 0;
    Level level = Level::L2;
    std::string payload;
    std::vector<Package> packages;
    std::string mode;
    std::string parentRunId;
    std::uint64_t parentRevision = 0;
    std::string checkpointId;
    std::uint32_t coreVersion = 1;
    std::uint32_t schemaVersion = 2;
};

enum class Status
{
    Ok,
    NotFound,
    Invalid,
    Conflict,
    MissingPackage,
    Corrupt,
    IncompatibleCore,
    UnsupportedSchema,
    Busy,
    IoError
};

struct Result
{
    Status status = Status::IoError;
    Checkpoint checkpoint;
    std::string detail;

    [[nodiscard]] bool ok() const
    {
        return status == Status::Ok;
    }
};

/// 交接快照所有权后可继续推进。只有 save 的成功结果才能确认该副本已提交。
/// 空 runId 选择最近保存的分支，指定级别时独立读取对应备份。失败不会发布半份快照。
class IStore
{
public:
    virtual ~IStore() = default;
    virtual std::future<Result> save(Checkpoint checkpoint) = 0;
    virtual std::future<Result> restore(std::string runId = {},
                                        std::optional<Level> level = std::nullopt) = 0;
    virtual std::future<Result> fork(std::string parentRunId,
                                     std::string newRunId,
                                     std::optional<Level> level = std::nullopt) = 0;
    virtual std::future<Result> install(Package package) = 0;
};
} // namespace milk::ports

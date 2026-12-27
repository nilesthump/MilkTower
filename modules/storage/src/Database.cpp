#include "Database.hpp"

#include "Sql.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace milk::storage
{
namespace
{
constexpr std::size_t kMaxPackages = 128;
constexpr std::size_t kMaxPackageBytes = 32 * 1024 * 1024;

void migrate(sqlite3* db)
{
    Transaction transaction(db);
    Statement version(db, "PRAGMA user_version");
    version.step();
    switch (version.number(0))
    {
        case 0:
            // 包字节与检查点共用同一事务。分支来源可在另一台设备，不要求父记录仍在本机。
            execute(db, R"sql(
                CREATE TABLE schema_migrations(version INTEGER PRIMARY KEY) STRICT;
                CREATE TABLE runs(
                    run_id TEXT PRIMARY KEY,
                    parent_run_id TEXT NOT NULL,
                    parent_revision INTEGER NOT NULL,
                    game_mode TEXT NOT NULL,
                    core_rules_version INTEGER NOT NULL
                ) STRICT;
                CREATE TABLE content_packages(
                    package_id TEXT NOT NULL,
                    package_version TEXT NOT NULL,
                    content_hash TEXT NOT NULL,
                    content BLOB NOT NULL,
                    PRIMARY KEY(package_id, package_version)
                ) STRICT;
                CREATE TABLE run_dependencies(
                    run_id TEXT NOT NULL REFERENCES runs(run_id),
                    package_id TEXT NOT NULL,
                    package_version TEXT NOT NULL,
                    content_hash TEXT NOT NULL,
                    PRIMARY KEY(run_id, package_id),
                    FOREIGN KEY(package_id, package_version)
                        REFERENCES content_packages(package_id, package_version)
                ) STRICT;
                CREATE TABLE checkpoints(
                    sequence INTEGER PRIMARY KEY,
                    checkpoint_id TEXT NOT NULL UNIQUE,
                    run_id TEXT NOT NULL REFERENCES runs(run_id),
                    revision INTEGER NOT NULL CHECK(revision >= 0),
                    checkpoint_level INTEGER NOT NULL CHECK(checkpoint_level IN (2, 3)),
                    save_schema_version INTEGER NOT NULL,
                    snapshot BLOB NOT NULL,
                    UNIQUE(run_id, revision, checkpoint_level)
                ) STRICT;
                INSERT INTO schema_migrations VALUES(1);
                PRAGMA user_version=1;
            )sql");
            break;
        case 1:
            break;
        default:
            throw Failure{Status::UnsupportedSchema, "不支持此数据库结构版本"};
    }
    transaction.commit();
}

bool validId(const std::string& id)
{
    return !id.empty() && id.size() <= 128 && id.find('\0') == std::string::npos;
}

std::string packageName(const Package& package)
{
    return package.id + "@" + package.version;
}

void resolve(sqlite3* db, Package& package)
{
    if (!validId(package.id) || !validId(package.version) ||
        package.data.size() > kMaxPackageBytes || (package.data.empty() && package.digest.empty()))
    {
        throw Failure{Status::Invalid, "无效规则包"};
    }

    if (!package.data.empty())
    {
        auto hash = digest(package.data);
        if (!package.digest.empty() && package.digest != hash)
        {
            throw Failure{Status::Corrupt, "规则包摘要不符 " + packageName(package)};
        }
        package.digest = std::move(hash);
    }

    Statement existing(db,
                       "SELECT content_hash, content FROM content_packages "
                       "WHERE package_id=? AND package_version=?",
                       package.id,
                       package.version);
    if (existing.step())
    {
        auto data = existing.bytes(1);
        if (digest(data) != existing.bytes(0))
        {
            throw Failure{Status::Corrupt, "本地规则包损坏 " + packageName(package)};
        }
        if (existing.bytes(0) != package.digest || (!package.data.empty() && package.data != data))
        {
            throw Failure{Status::Conflict, "同版本规则包冲突 " + packageName(package)};
        }
        package.data = std::move(data);
        return;
    }
    if (package.data.empty())
    {
        throw Failure{Status::MissingPackage, "缺少规则包 " + packageName(package)};
    }
    Statement(db,
              "INSERT INTO content_packages VALUES(?,?,?,?)",
              package.id,
              package.version,
              package.digest,
              Blob{package.data})
        .step();
}

std::vector<Package> dependencies(sqlite3* db, const std::string& runId)
{
    Statement rows(db,
                   R"sql(
        SELECT d.package_id, d.package_version, d.content_hash, p.content_hash, p.content
        FROM run_dependencies d LEFT JOIN content_packages p USING(package_id, package_version)
        WHERE d.run_id=? ORDER BY d.package_id
    )sql",
                   runId);
    std::vector<Package> packages;
    std::size_t available = kMaxPackageBytes;
    while (rows.step())
    {
        Package package{rows.bytes(0), rows.bytes(1), rows.bytes(2), rows.bytes(4)};
        if (package.data.empty())
        {
            throw Failure{Status::MissingPackage, "缺少规则包 " + packageName(package)};
        }
        if (packages.size() >= kMaxPackages || package.data.size() > available ||
            rows.bytes(3) != package.digest || digest(package.data) != package.digest)
        {
            throw Failure{Status::Corrupt, "规则依赖损坏 " + packageName(package)};
        }
        available -= package.data.size();
        packages.push_back(std::move(package));
    }
    return packages;
}

void bindRun(sqlite3* db, Checkpoint& checkpoint, bool createOnly)
{
    Statement run(db,
                  "SELECT parent_run_id, parent_revision, game_mode, core_rules_version "
                  "FROM runs WHERE run_id=?",
                  checkpoint.runId);
    if (run.step())
    {
        if (createOnly || run.number(3) != checkpoint.coreVersion ||
            (!checkpoint.mode.empty() && run.bytes(2) != checkpoint.mode) ||
            (!checkpoint.parentRunId.empty() && (run.bytes(0) != checkpoint.parentRunId ||
                                                 run.number(1) != checkpoint.parentRevision)))
        {
            throw Failure{Status::Conflict, "分支已存在或来源不符"};
        }
        checkpoint.mode = run.bytes(2);
        checkpoint.parentRunId = run.bytes(0);
        checkpoint.parentRevision = run.number(1);
        auto stored = dependencies(db, checkpoint.runId);
        if (!checkpoint.packages.empty() &&
            !std::equal(stored.begin(),
                        stored.end(),
                        checkpoint.packages.begin(),
                        checkpoint.packages.end(),
                        [](const Package& a, const Package& b)
                        {
                            return a.id == b.id && a.version == b.version && a.digest == b.digest;
                        }))
        {
            throw Failure{Status::Conflict, "存档依赖已固定"};
        }
        checkpoint.packages = std::move(stored);
        return;
    }

    Statement(db,
              "INSERT INTO runs VALUES(?,?,?,?,?)",
              checkpoint.runId,
              checkpoint.parentRunId,
              checkpoint.parentRevision,
              checkpoint.mode,
              checkpoint.coreVersion)
        .step();
    for (const auto& package : checkpoint.packages)
    {
        Statement(db,
                  "INSERT INTO run_dependencies VALUES(?,?,?,?)",
                  checkpoint.runId,
                  package.id,
                  package.version,
                  package.digest)
            .step();
    }
}
} // namespace

Database::Database(std::string path, std::uint32_t coreVersion)
    : mPath(std::move(path)),
      mCoreVersion(coreVersion)
{
}

void Database::open()
{
    if (mConnection)
    {
        return;
    }
    if (mPath.empty() || mPath.find('\0') != std::string::npos)
    {
        throw Failure{Status::Invalid, "无效存档路径"};
    }

    sqlite3* raw = nullptr;
    const int code =
        sqlite3_open_v2(mPath.c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    decltype(mConnection) connection(raw, sqlite3_close_v2);
    checkSql(raw, code);
    checkSql(raw, sqlite3_busy_timeout(raw, 2000));
    sqlite3_limit(raw, SQLITE_LIMIT_LENGTH, static_cast<int>(kMaxPackageBytes + 4096));
    execute(raw, "PRAGMA foreign_keys=ON; PRAGMA synchronous=FULL; PRAGMA trusted_schema=OFF;");
    migrate(raw);
    mConnection = std::move(connection);
}

void Database::checkCompatibility(const Checkpoint& checkpoint) const
{
    if (checkpoint.schemaVersion != 1 && checkpoint.schemaVersion != 2)
    {
        throw Failure{Status::UnsupportedSchema,
                      "无法迁移存档结构 " + std::to_string(checkpoint.schemaVersion)};
    }
    if (!mCoreVersion || checkpoint.coreVersion != mCoreVersion)
    {
        throw Failure{Status::IncompatibleCore,
                      "核心规则版本不兼容 " + std::to_string(checkpoint.coreVersion)};
    }
}

void Database::write(Checkpoint& checkpoint, bool createOnly)
{
    checkCompatibility(checkpoint);
    if (!validId(checkpoint.runId) || checkpoint.payload.empty() ||
        checkpoint.payload.size() > kMaxSnapshotSize ||
        (checkpoint.level != Level::L2 && checkpoint.level != Level::L3) ||
        (!checkpoint.mode.empty() && !validId(checkpoint.mode)) ||
        (!checkpoint.parentRunId.empty() && !validId(checkpoint.parentRunId)) ||
        (checkpoint.parentRunId.empty() && checkpoint.parentRevision != 0) ||
        checkpoint.parentRunId == checkpoint.runId ||
        checkpoint.parentRevision > checkpoint.revision)
    {
        throw Failure{Status::Invalid, "无效检查点"};
    }
    auto* db = mConnection.get();
    const auto level = static_cast<int>(checkpoint.level);
    if (checkpoint.checkpointId.empty())
    {
        checkpoint.checkpointId = checkpoint.runId + "/" + std::to_string(checkpoint.revision) +
                                  "/" + std::to_string(level);
    }

    if (checkpoint.packages.size() > kMaxPackages)
    {
        throw Failure{Status::Invalid, "规则包数量超限"};
    }
    std::sort(checkpoint.packages.begin(),
              checkpoint.packages.end(),
              [](const Package& a, const Package& b)
              {
                  return a.id < b.id;
              });
    // 按引用逐一扣减预算，避免先读完全部本地规则包才发现总容量越界。
    std::size_t available = kMaxPackageBytes;
    for (auto& package : checkpoint.packages)
    {
        resolve(db, package);
        if (package.data.size() > available)
        {
            throw Failure{Status::Invalid, "规则包总大小超限"};
        }
        available -= package.data.size();
    }
    bindRun(db, checkpoint, createOnly);

    const auto bytes = encode(checkpoint);
    Statement previous(db,
                       "SELECT snapshot FROM checkpoints WHERE checkpoint_id=?",
                       checkpoint.checkpointId);
    if (previous.step())
    {
        if (previous.bytes(0) != bytes)
        {
            throw Failure{Status::Conflict, "检查点标识已绑定其他快照"};
        }
        return;
    }

    Statement(db,
              "INSERT INTO checkpoints(checkpoint_id, run_id, revision, checkpoint_level, "
              "save_schema_version, snapshot) VALUES(?,?,?,?,?,?)",
              checkpoint.checkpointId,
              checkpoint.runId,
              checkpoint.revision,
              level,
              checkpoint.schemaVersion,
              Blob{bytes})
        .step();
}

Checkpoint Database::read(const std::string& runId, std::optional<Level> level)
{
    if (level && *level != Level::L2 && *level != Level::L3)
    {
        throw Failure{Status::Invalid, "检查点级别无效"};
    }
    // 每个分支先取最高逻辑版本，再取最近真正推进的分支，防止迟到的 L2 让恢复位置倒退。
    Statement row(mConnection.get(),
                  R"sql(
        WITH candidates AS (
            SELECT sequence, row_number() OVER (
                PARTITION BY run_id ORDER BY revision DESC, checkpoint_level DESC
            ) AS position
            FROM checkpoints
            WHERE (?1='' OR run_id=?1) AND (?2=0 OR checkpoint_level=?2)
        )
        SELECT c.run_id, c.revision, c.checkpoint_level, c.checkpoint_id, c.save_schema_version,
               r.game_mode, r.parent_run_id, r.parent_revision, r.core_rules_version, c.snapshot
        FROM candidates JOIN checkpoints c USING(sequence) JOIN runs r USING(run_id)
        WHERE position=1 ORDER BY sequence DESC LIMIT 1
    )sql",
                  runId,
                  level ? static_cast<int>(*level) : 0);
    if (!row.step())
    {
        throw Failure{Status::NotFound, "找不到检查点"};
    }

    Checkpoint checkpoint;
    checkpoint.runId = row.bytes(0);
    checkpoint.revision = row.number(1);
    checkpoint.level = static_cast<Level>(row.number(2));
    checkpoint.checkpointId = row.bytes(3);
    checkpoint.schemaVersion = row.version(4);
    checkpoint.mode = row.bytes(5);
    checkpoint.parentRunId = row.bytes(6);
    checkpoint.parentRevision = row.number(7);
    checkpoint.coreVersion = row.version(8);
    checkCompatibility(checkpoint);
    checkpoint.packages = dependencies(mConnection.get(), checkpoint.runId);
    decode(checkpoint, row.bytes(9));
    return checkpoint;
}

Checkpoint Database::save(Checkpoint checkpoint)
{
    Transaction transaction(mConnection.get());
    write(checkpoint, false);
    transaction.commit();
    return checkpoint;
}

Checkpoint Database::restore(const std::string& runId, std::optional<Level> level)
{
    Transaction transaction(mConnection.get(), false);
    auto checkpoint = read(runId, level);
    transaction.commit();
    return checkpoint;
}

Checkpoint Database::fork(const std::string& parentRunId,
                          const std::string& newRunId,
                          std::optional<Level> level)
{
    Transaction transaction(mConnection.get());
    auto checkpoint = read(parentRunId, level);
    checkpoint.parentRunId = std::move(checkpoint.runId);
    checkpoint.parentRevision = checkpoint.revision;
    checkpoint.runId = newRunId;
    checkpoint.checkpointId.clear();
    write(checkpoint, true);
    transaction.commit();
    return checkpoint;
}

void Database::install(const Package& package)
{
    Transaction transaction(mConnection.get());
    auto copy = package;
    resolve(mConnection.get(), copy);
    transaction.commit();
}
} // namespace milk::storage

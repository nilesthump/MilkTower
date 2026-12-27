#include "milk/storage/Store.hpp"

#include <gtest/gtest.h>
#include <sqlite3.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <limits>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace milk::storage
{
namespace
{
using namespace std::chrono_literals;

Package rules(std::string version = "1", std::string data = "cards")
{
    return {"deck", std::move(version), digest(data), std::move(data)};
}

Checkpoint sample(std::uint64_t revision = 7, Level level = Level::L2)
{
    Checkpoint checkpoint;
    checkpoint.runId = "branch";
    checkpoint.level = level;
    checkpoint.revision = revision;
    checkpoint.payload = std::string("turn\0\xff", 6);
    checkpoint.mode = "duo";
    checkpoint.packages.push_back(rules());
    return checkpoint;
}

class StoreFile : public testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_EQ(sqlite3_open(mPath.c_str(), &mDb), SQLITE_OK);
    }

    void TearDown() override
    {
        EXPECT_EQ(sqlite3_close(mDb), SQLITE_OK);
        std::filesystem::remove(mPath);
    }

    void execute(const char* sql)
    {
        ASSERT_EQ(sqlite3_exec(mDb, sql, nullptr, nullptr, nullptr), SQLITE_OK)
            << sqlite3_errmsg(mDb);
    }

    std::string mPath =
        testing::TempDir() + "milk-" + std::to_string(std::random_device{}()) + ".sqlite";
    sqlite3* mDb = nullptr;
};

TEST(StoreFileDigest, IsStableForBinaryAndUtf8Data)
{
    EXPECT_EQ(digest("hello"), "a430d84680aabd0b");
    EXPECT_NE(digest("a"), digest(std::string("a\0", 2)));
    EXPECT_NE(digest("奶蛙"), digest("奶鼠"));
}

TEST_F(StoreFile, WritesInOrderAndDrainsBeforeDestruction)
{
    std::future<Result> first;
    std::future<Result> second;
    std::future<Result> latest;
    {
        Store store(mPath);
        EXPECT_EQ(store.restore().get().status, Status::NotFound);
        // 测试连接仅充当闸门。用独占锁避免和等待写入的连接竞争共享锁升级。
        ASSERT_NO_FATAL_FAILURE(execute("BEGIN EXCLUSIVE"));
        first = store.save(sample(8, Level::L3));
        second = store.save(sample(9));
        latest = store.restore();
        EXPECT_EQ(first.wait_for(10ms), std::future_status::timeout);
        EXPECT_EQ(latest.wait_for(0ms), std::future_status::timeout);
        ASSERT_NO_FATAL_FAILURE(execute("COMMIT"));
    }

    ASSERT_TRUE(first.get().ok());
    ASSERT_TRUE(second.get().ok());
    EXPECT_EQ(latest.get().checkpoint.revision, 9U);
    Store reopened(mPath);
    auto result = reopened.restore().get();
    ASSERT_TRUE(result.ok()) << result.detail;
    EXPECT_EQ(result.checkpoint.payload, sample().payload);
    EXPECT_EQ(result.checkpoint.mode, "duo");
    ASSERT_EQ(result.checkpoint.packages.size(), 1U);
    EXPECT_EQ(result.checkpoint.packages.front().data, "cards");
    EXPECT_EQ(reopened.restore("branch", Level::L3).get().checkpoint.revision, 8U);
}

TEST_F(StoreFile, BusyWriterDoesNotPublishAndCanRetrySameCheckpointAfterUnlock)
{
    Store store(mPath);
    ASSERT_TRUE(store.save(sample(7)).get().ok());
    ASSERT_NO_FATAL_FAILURE(execute("BEGIN IMMEDIATE"));
    // 实际走 SQLite 的有界等待。等写者返回类型化失败再释放，排除两个写者同时升级锁。
    const auto pending = sample(8, Level::L3);
    const auto blocked = store.save(pending).get();
    ASSERT_NO_FATAL_FAILURE(execute("ROLLBACK"));
    EXPECT_EQ(blocked.status, Status::Busy) << blocked.detail;
    const auto previous = store.restore().get();
    ASSERT_TRUE(previous.ok()) << previous.detail;
    EXPECT_EQ(previous.checkpoint.revision, 7U);
    EXPECT_EQ(store.restore("branch", Level::L3).get().status, Status::NotFound);
    const auto retry = store.save(pending).get();
    ASSERT_TRUE(retry.ok()) << retry.detail;
    EXPECT_EQ(store.restore("branch", Level::L3).get().checkpoint.revision, 8U);
}

TEST_F(StoreFile, OlderRoundsDoNotSupersedeANodeOrAnotherBranch)
{
    Store store(mPath);
    ASSERT_TRUE(store.save(sample(10, Level::L3)).get().ok());
    ASSERT_TRUE(store.save(sample(10)).get().ok());
    ASSERT_TRUE(store.save(sample(9)).get().ok());
    EXPECT_EQ(store.restore().get().checkpoint.level, Level::L3);
    auto other = sample(1);
    other.runId = "other";
    ASSERT_TRUE(store.save(other).get().ok());
    ASSERT_TRUE(store.save(sample(8)).get().ok());
    EXPECT_EQ(store.restore().get().checkpoint.runId, "other");
    EXPECT_EQ(store.restore("branch", Level::L2).get().checkpoint.revision, 10U);
    execute("DELETE FROM checkpoints WHERE checkpoint_level=2");
    EXPECT_EQ(store.restore("branch", Level::L2).get().status, Status::NotFound);
    EXPECT_EQ(store.restore("branch").get().checkpoint.level, Level::L3);
}

TEST(Store, RetryIsIdempotentButCannotOverwriteTheSameIdentity)
{
    Store store(":memory:");
    auto snapshot = sample();
    snapshot.checkpointId = "unique";
    ASSERT_TRUE(store.save(snapshot).get().ok());
    EXPECT_EQ(store.save(snapshot).get().checkpoint.checkpointId, "unique");
    snapshot.payload = "replacement";
    EXPECT_EQ(store.save(snapshot).get().status, Status::Conflict);
    snapshot.checkpointId = "different";
    EXPECT_EQ(store.save(snapshot).get().status, Status::Conflict);
    EXPECT_EQ(store.restore().get().checkpoint.payload, sample().payload);
}

TEST(Store, VersionsCoexistAndCannotSilentlyReplaceDependencies)
{
    Store store(":memory:");
    auto old = sample();
    old.packages[0].data.clear();
    const auto missing = store.save(old).get();
    EXPECT_EQ(missing.status, Status::MissingPackage);
    EXPECT_NE(missing.detail.find("deck@1"), std::string::npos);
    ASSERT_TRUE(store.install(rules()).get().ok());
    ASSERT_TRUE(store.save(old).get().ok());
    EXPECT_EQ(store.install(rules("1", "different")).get().status, Status::Conflict);

    auto updated = sample(8);
    updated.packages = {rules("2", "new deck")};
    EXPECT_EQ(store.save(updated).get().status, Status::Conflict);
    updated.runId = "new";
    ASSERT_TRUE(store.save(updated).get().ok());
    const auto original = store.restore("branch").get();
    const auto newer = store.restore("new").get();
    ASSERT_TRUE(original.ok());
    ASSERT_TRUE(newer.ok());
    EXPECT_EQ(original.checkpoint.packages.at(0).data, "cards");
    EXPECT_EQ(newer.checkpoint.packages.at(0).data, "new deck");
    EXPECT_EQ(original.checkpoint.revision, 7U);
}

TEST(Store, ForkPreservesOriginStateAndKeepsFutureWritesIsolated)
{
    Store store(":memory:");
    ASSERT_TRUE(store.save(sample(7, Level::L3)).get().ok());
    ASSERT_TRUE(store.save(sample(8)).get().ok());
    const auto fork = store.fork("branch", "copy", Level::L3).get();
    ASSERT_TRUE(fork.ok()) << fork.detail;
    EXPECT_EQ(fork.checkpoint.payload, sample().payload);
    EXPECT_EQ(fork.checkpoint.parentRunId, "branch");
    EXPECT_EQ(fork.checkpoint.parentRevision, 7U);
    EXPECT_EQ(fork.checkpoint.runId, "copy");
    EXPECT_EQ(fork.checkpoint.mode, "duo");
    EXPECT_EQ(fork.checkpoint.packages.at(0).data, "cards");
    EXPECT_EQ(store.fork("branch", "copy").get().status, Status::Conflict);

    auto next = sample(9);
    next.runId = "copy";
    next.packages.clear();
    next.payload = "continued";
    ASSERT_TRUE(store.save(next).get().ok());
    EXPECT_EQ(store.restore("copy").get().checkpoint.parentRunId, "branch");
    EXPECT_EQ(store.restore("copy").get().checkpoint.payload, "continued");
    EXPECT_EQ(store.restore("branch").get().checkpoint.payload, sample().payload);
}

TEST_F(StoreFile, FailedCommitDoesNotLeakPackagesOrAnUnusableBranch)
{
    Store store(mPath);
    ASSERT_TRUE(store.save(sample()).get().ok());
    execute(R"sql(
        CREATE TRIGGER interrupt_write BEFORE INSERT ON checkpoints
        BEGIN SELECT RAISE(ABORT, 'interrupted'); END;
    )sql");
    auto next = sample(8, Level::L3);
    next.runId = "lost";
    next.packages = {rules("3", "rollback")};
    EXPECT_FALSE(store.save(next).get().ok());
    execute("DROP TRIGGER interrupt_write");
    EXPECT_EQ(store.restore("lost").get().status, Status::NotFound);
    EXPECT_EQ(store.restore().get().checkpoint.revision, 7U);
    next.packages[0].data.clear();
    EXPECT_EQ(store.save(next).get().status, Status::MissingPackage);
    EXPECT_TRUE(store.fork("branch", "lost").get().ok());
}

TEST_F(StoreFile, MigrationWorksOnACopyAndKeepsTheOldCheckpointIntact)
{
    Store store(mPath);
    auto legacy = sample();
    legacy.schemaVersion = 1;
    ASSERT_TRUE(store.save(legacy).get().ok());
    auto migrated = store.restore().get();
    ASSERT_TRUE(migrated.ok());
    EXPECT_EQ(migrated.checkpoint.schemaVersion, 2U);
    EXPECT_EQ(migrated.checkpoint.payload, legacy.payload);
    execute("DELETE FROM checkpoints WHERE save_schema_version<>1");
    ASSERT_TRUE(store.restore().get().ok());
    ++migrated.checkpoint.revision;
    migrated.checkpoint.checkpointId.clear();
    ASSERT_TRUE(store.save(migrated.checkpoint).get().ok());
    execute("UPDATE checkpoints SET save_schema_version=99 WHERE revision=8");
    EXPECT_EQ(store.restore().get().status, Status::UnsupportedSchema);
    execute("DELETE FROM checkpoints WHERE revision=8");
    EXPECT_EQ(store.restore().get().checkpoint.revision, 7U);
}

TEST_F(StoreFile, NewerCoreOrDatabaseCannotSilentlyReinterpretProgress)
{
    {
        Store current(mPath);
        ASSERT_TRUE(current.save(sample()).get().ok());
    }
    {
        Store future(mPath, 2);
        EXPECT_EQ(future.restore().get().status, Status::IncompatibleCore);
        EXPECT_EQ(future.save(sample(8)).get().status, Status::IncompatibleCore);
    }
    execute("PRAGMA user_version=30");
    Store current(mPath);
    EXPECT_EQ(current.restore().get().status, Status::UnsupportedSchema);
    execute("PRAGMA user_version=1");
    EXPECT_EQ(current.restore().get().checkpoint.revision, 7U);
}

TEST_F(StoreFile, CorruptRoundCannotReplaceIndependentNodeBackup)
{
    Store store(mPath);
    ASSERT_TRUE(store.save(sample(4, Level::L3)).get().ok());
    ASSERT_TRUE(store.save(sample(6)).get().ok());
    execute("UPDATE checkpoints SET snapshot=X'0802128301' WHERE revision=6");
    EXPECT_EQ(store.restore().get().status, Status::Corrupt);
    EXPECT_EQ(store.restore("branch", Level::L3).get().checkpoint.revision, 4U);
    execute("UPDATE content_packages SET content=X'00'");
    EXPECT_EQ(store.restore("branch", Level::L3).get().status, Status::Corrupt);
    execute("PRAGMA foreign_keys=OFF; DELETE FROM content_packages");
    EXPECT_EQ(store.restore().get().status, Status::MissingPackage);
}

TEST_F(StoreFile, WideVersionsCannotAliasCompatibleValues)
{
    Store store(mPath);
    ASSERT_TRUE(store.save(sample()).get().ok());
    execute("UPDATE checkpoints SET save_schema_version=4294967298");
    EXPECT_EQ(store.restore().get().status, Status::Corrupt);
    execute("UPDATE checkpoints SET save_schema_version=2; "
            "UPDATE runs SET core_rules_version=4294967297");
    EXPECT_EQ(store.restore().get().status, Status::Corrupt);
}

TEST(Store, SupportsBinarySnapshotsLargerThanTheNetworkFrame)
{
    Store store(":memory:");
    auto checkpoint = sample();
    checkpoint.payload.assign(256 * 1024, '\0');
    checkpoint.payload.back() = static_cast<char>(255);
    ASSERT_TRUE(store.save(checkpoint).get().ok());
    EXPECT_EQ(store.restore().get().checkpoint.payload, checkpoint.payload);
    auto excess = sample(8);
    excess.packages.assign(129, rules());
    EXPECT_EQ(store.save(excess).get().status, Status::Invalid);
    EXPECT_EQ(store.restore().get().checkpoint.revision, 7U);
}

TEST(Store, RejectsInvalidRequestsAndUnavailableStorage)
{
    Store store(":memory:");
    auto bad = sample();
    bad.packages[0].data += "!";
    EXPECT_EQ(store.save(bad).get().status, Status::Corrupt);
    bad = sample(std::numeric_limits<std::uint64_t>::max());
    EXPECT_EQ(store.save(bad).get().status, Status::Invalid);
    bad = sample();
    bad.payload.clear();
    EXPECT_EQ(store.save(bad).get().status, Status::Invalid);
    bad = sample();
    bad.checkpointId.assign(193, 'x');
    EXPECT_EQ(store.save(bad).get().status, Status::Invalid);
    EXPECT_EQ(store.restore().get().status, Status::NotFound);
    Store invalidPath(testing::TempDir());
    EXPECT_EQ(invalidPath.save(sample()).get().status, Status::IoError);
}
} // namespace
} // namespace milk::storage

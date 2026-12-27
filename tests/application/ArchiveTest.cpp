#include "milk/application/Archive.hpp"

#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/ports/Fields.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
using namespace milk::battle;
using Tower = milk::application::Run;
constexpr DefinitionId kMixed{1}, kGuard{2};
constexpr EnemyId kEnemy{7};

RunSetup archiveRules()
{
    RunSetup setup;
    setup.cards = {{kMixed, 1, {Draw{1}, Attack{3}}}, {kGuard, 1, {Shield{1}}}};
    setup.deck.assign(5, kMixed);
    setup.energy = 2;
    setup.handSize = 1;
    setup.mode.startingGold = 10;
    setup.mode.teamGold = 12;
    setup.mode.transfers = {true, true, true};
    setup.mode.route.method = VoteMethod::Plurality;
    setup.entries = {11, 12};
    setup.stage.floors = {{11, 12}, {21}, {31}};
    setup.nodes = {{11, "山路", NodeKind::Battle, {21}},
                   {12, "小铺", NodeKind::Shop, {21}},
                   {21, "许愿", NodeKind::Story, {31}},
                   {31, "塔顶", NodeKind::Boss, {}, {{kEnemy, Fighter{3, 3}, 1}}}};
    Fighter guard{9, 9};
    guard.reactions.push_back({ReactionKind::Counter, 2, 1, 1});
    setup.nodes[0].encounters = {{1, {{kEnemy, guard, 1}}}, {2, {{kEnemy, guard, 1}}}};
    setup.nodes[1].options = {{1, "护符", 8, ResourceOwner::Personal, 1, kGuard},
                              {2, "糖水", 3, ResourceOwner::Personal, 0, {}, 6}};
    setup.nodes[2].decision = VotePolicy{VoteMethod::Plurality, VoteUnit::Character};
    setup.nodes[2].options = {{1, "全队许愿", 5, ResourceOwner::Team, 0, kGuard},
                              {2, "拾取金币", 0, ResourceOwner::Personal, 0, {}, 0, 7}};
    return setup;
}

Tower newGame()
{
    auto setup = archiveRules();
    setup.seed = 876543;
    setup.seats = 2;
    setup.avatars = {4, 2};
    return std::get<Tower>(Tower::create(setup));
}

// 副本总是从原始规则加增量记录恢复。每次恢复后继续用恢复出的实例推进，而非只检查字段。
void checkpoint(Tower& run, Records& replica)
{
    const auto current = RunArchive::capture(run);
    const auto bytes = RunArchive::encode(current, replica);
    ASSERT_TRUE(RunArchive::merge(replica, bytes));
    ASSERT_EQ(replica, current);
    auto restored = RunArchive::restore(archiveRules(), replica);
    ASSERT_TRUE(restored);
    EXPECT_EQ(runChecksum(*restored), runChecksum(run));
    EXPECT_EQ(RunArchive::capture(*restored), current);
    if (const auto* battle = run.battleState())
    {
        ASSERT_NE(restored->battleState(), nullptr);
        EXPECT_EQ(*restored->battleState(), *battle);
    }
    run = std::move(*restored);
}

void cast(Tower& run, std::size_t seat)
{
    const auto& hero = run.battleState()->characters.at(seat);
    ASSERT_FALSE(hero.hand.empty());
    ASSERT_TRUE(run.submit(Play{hero.id, hero.hand.front().id, kEnemy}).accepted);
}

TEST(Archive, VersionOnePendingRoundMigratesOnCopyAndRejectsUnknownSchema)
{
    auto run = newGame();
    ASSERT_TRUE(run.vote(0, 11));
    ASSERT_TRUE(run.vote(1, 11));
    ASSERT_NO_FATAL_FAILURE(cast(run, 0));
    auto old = RunArchive::capture(run);
    // 结构 1 的战斗记录以窗口号结束，不含后来加入的随机选敌状态。
    old.at(1).replace(0, 4, ports::pack(std::uint32_t{1}));
    old.at(3).resize(old.at(3).size() - 8);
    const auto original = old;
    ASSERT_TRUE(RunArchive::legacy(old));
    auto restored = RunArchive::restore(archiveRules(), old);
    ASSERT_TRUE(restored);
    EXPECT_EQ(old, original);
    EXPECT_EQ(legacyRunChecksum(*restored), legacyRunChecksum(run));
    EXPECT_FALSE(RunArchive::legacy(RunArchive::capture(*restored)));
    ASSERT_NO_FATAL_FAILURE(cast(*restored, 1));
    ASSERT_NO_FATAL_FAILURE(cast(run, 1));
    EXPECT_EQ(legacyRunChecksum(*restored), legacyRunChecksum(run));
    old.at(1).replace(0, 4, ports::pack(std::uint32_t{3}));
    EXPECT_FALSE(RunArchive::restore(archiveRules(), old));
}

TEST(Archive, PendingDrawAndSubsequentRoundsResumeWithoutRepeatingTheImmediateStep)
{
    auto run = newGame();
    Records replica;
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_TRUE(run.vote(1, 11));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_EQ(run.state(1).routeVote, 11U);
    ASSERT_TRUE(run.vote(0, 11));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_EQ(run.avatars(), (std::vector<std::size_t>{4, 2}));
    EXPECT_EQ(run.generation().seed, 876543U);
    const auto encounter = run.findNode(11)->encounterId;
    ASSERT_NE(encounter, 0U);
    ASSERT_NO_FATAL_FAILURE(cast(run, 0));
    const auto expected = *run.battleState();
    ASSERT_EQ(expected.pending.size(), 1U);
    ASSERT_EQ(expected.pending.front().results.size(), 1U);
    ASSERT_EQ(expected.pending.front().results.front().drawnCards.size(), 1U);
    EXPECT_TRUE(expected.pending.front().hasAppliedEffect);
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_NO_FATAL_FAILURE(cast(run, 1));
    EXPECT_EQ(run.battleState()->round, 2U);
    EXPECT_EQ(run.battleState()->characters[0].hand, expected.characters[0].hand);
    EXPECT_EQ(run.battleState()->characters[0].drawPile, expected.characters[0].drawPile);
    EXPECT_EQ(run.battleState()->enemies.front().body.reactions.front().remaining, 0);
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_NO_FATAL_FAILURE(cast(run, 1));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_NO_FATAL_FAILURE(cast(run, 0));
    ASSERT_EQ(run.battleState()->phase, Phase::EnemyTurn);
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_TRUE(run.submit(AdvanceEnemy{}).accepted);
    ASSERT_EQ(run.battleState()->turn, 2U);
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_NO_FATAL_FAILURE(cast(run, 0));
    ASSERT_NO_FATAL_FAILURE(cast(run, 1));
    ASSERT_EQ(run.state().phase, RunPhase::Reward);
    ASSERT_TRUE(run.reward(0, kGuard));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_EQ(run.state().deck.size(), 5U);
    EXPECT_TRUE(run.rewarded(0));
    EXPECT_FALSE(run.reward(0, kGuard));
    const auto before = replica.size();
    ASSERT_TRUE(run.reward(1, std::nullopt));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_LT(replica.size(), before);
    EXPECT_EQ(run.battleState(), nullptr);
    EXPECT_EQ(run.state().deck.back().definition, kGuard);
    EXPECT_EQ(run.state(1).deck.size(), 5U);
    EXPECT_EQ(run.findNode(11)->encounterId, encounter);
}

TEST(Archive, ShopConflictAndStoryVotePreserveDraftsBalancesAndOwnership)
{
    auto run = newGame();
    Records replica;
    ASSERT_TRUE(run.vote(0, 12));
    ASSERT_TRUE(run.vote(1, 12));
    ASSERT_TRUE(run.choose(0, 1));
    ASSERT_TRUE(run.confirm(0));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_TRUE(run.choose(1, 1));
    ASSERT_TRUE(run.confirm(1));
    ASSERT_TRUE(run.conflict());
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_TRUE(run.conflict());
    EXPECT_EQ(run.state().option, 1U);
    EXPECT_FALSE(run.state().confirmed);
    ASSERT_TRUE(run.choose(1, 0));
    ASSERT_TRUE(run.confirm(1));
    ASSERT_TRUE(run.confirm(0));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_EQ(run.state().gold, 2);
    EXPECT_EQ(run.state(1).gold, 10);
    EXPECT_EQ(run.state().deck.size(), 6U);
    ASSERT_TRUE(run.assign({0, 0}));
    ASSERT_TRUE(run.vote(0, 21));
    ASSERT_TRUE(run.choose(0, 1));
    ASSERT_TRUE(run.choose(1, 2));
    ASSERT_TRUE(run.confirm(1));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_EQ(run.controllers(), (std::vector<std::size_t>{0, 0}));
    EXPECT_EQ(run.controlVersion(), 2U);
    EXPECT_TRUE(run.state(1).confirmed);
    ASSERT_TRUE(run.confirm(0));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_EQ(run.teamGold(), 7);
    EXPECT_EQ(run.state().deck.size(), 7U);
    EXPECT_EQ(run.state(1).deck.size(), 6U);
    EXPECT_FALSE(run.confirm(0));
    EXPECT_EQ(run.teamGold(), 7);
}

TEST(Archive, AccountBalancesStayWithTheOriginalCharactersAcrossAControlChange)
{
    auto run = newGame();
    Records replica;
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_TRUE(run.transfer(0, ResourceOwner::Personal, ResourceOwner::Personal, 1, 4));
    ASSERT_TRUE(run.transfer(1, ResourceOwner::Personal, ResourceOwner::Team, 1, 3));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    ASSERT_TRUE(run.assign({1, 0}));
    ASSERT_TRUE(run.transfer(1, ResourceOwner::Team, ResourceOwner::Personal, 1, 2));
    ASSERT_NO_FATAL_FAILURE(checkpoint(run, replica));
    EXPECT_EQ(run.controllers(), (std::vector<std::size_t>{1, 0}));
    EXPECT_EQ(run.state(0).gold, 6);
    EXPECT_EQ(run.state(1).gold, 13);
    EXPECT_EQ(run.teamGold(), 13);
}

TEST(Archive, CorruptMissingAndExtraRecordsAreRejected)
{
    auto run = newGame();
    ASSERT_TRUE(run.vote(0, 11));
    ASSERT_TRUE(run.vote(1, 11));
    ASSERT_NO_FATAL_FAILURE(cast(run, 0));
    const auto records = RunArchive::capture(run);
    for (const auto& [key, value] : records)
    {
        SCOPED_TRACE(key);
        auto broken = records;
        broken.erase(key);
        EXPECT_FALSE(RunArchive::restore(archiveRules(), broken));
        ASSERT_FALSE(value.empty());
        broken[key] = value.substr(0, value.size() - 1);
        EXPECT_FALSE(RunArchive::restore(archiveRules(), broken));
        broken[key] = value + "!";
        EXPECT_FALSE(RunArchive::restore(archiveRules(), broken));
    }
    auto extra = records;
    extra[98765] = "unknown";
    EXPECT_FALSE(RunArchive::restore(archiveRules(), extra));
    auto wrong = archiveRules();
    wrong.stage.algorithm = 2;
    EXPECT_FALSE(RunArchive::restore(wrong, records));
    wrong = archiveRules();
    wrong.cards.erase(wrong.cards.begin());
    EXPECT_FALSE(RunArchive::restore(wrong, records));
}

TEST(Archive, DeltasAddReplaceAndDeleteRecordsAndMalformedBatchesAreAtomic)
{
    const Records original{{1, "first"}, {2, "old"}};
    const Records modified{{1, "changed"}, {3, std::string("n\0w", 3)}};
    auto replica = original;
    const auto delta = RunArchive::encode(modified, original);
    ASSERT_TRUE(RunArchive::merge(replica, delta));
    EXPECT_EQ(replica, modified);
    ASSERT_TRUE(RunArchive::merge(replica, RunArchive::encode(modified, modified)));
    EXPECT_EQ(replica, modified);
    const auto duplicate =
        ports::pack(std::vector<std::uint32_t>{1, 1}, std::vector<std::string>{"bad", "last"});
    const auto mismatch =
        ports::pack(std::vector<std::uint32_t>{1, 2}, std::vector<std::string>{"only"});
    for (const auto& broken : {duplicate, mismatch, delta.substr(0, delta.size() - 1), delta + "!"})
    {
        EXPECT_FALSE(RunArchive::merge(replica, broken));
        EXPECT_EQ(replica, modified);
    }
    ASSERT_TRUE(RunArchive::merge(replica, RunArchive::encode({}, modified)));
    EXPECT_TRUE(replica.empty());
}
} // namespace
} // namespace milk::application

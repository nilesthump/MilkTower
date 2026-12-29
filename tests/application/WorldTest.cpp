#include "TowerFile.hpp"

#include "milk/application/Archive.hpp"
#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
#include "milk/application/World.hpp"
#include "milk/content/RuleCatalog.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
using Tower = milk::application::Run;
using namespace milk::battle;
RunSetup campaign()
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    if (loader.reload(root / "cards"))
    {
        throw std::runtime_error("无法读取牌组");
    }
    auto loaded = game::loadTower(root / "tower.json", *loader.current());
    if (const auto* error = std::get_if<std::string>(&loaded))
    {
        throw std::runtime_error(*error);
    }
    return std::get<RunSetup>(loaded);
}

TEST(World, GrowthRoundsOnlyOnceForEveryScale)
{
    EXPECT_EQ(scaledStat(35, 8, 1, 100), 35);
    EXPECT_EQ(scaledStat(35, 8, 5, 200), 93);
    EXPECT_EQ(scaledStat(35, 8, 9, 200), 115);
    EXPECT_EQ(scaledStat(52, 8, 9, 135), 116);
    EXPECT_EQ(scaledStat(9, 5, 9, 90), 12);
    EXPECT_EQ(scaledStat(96, 6, 9, 200), 285);
    EXPECT_EQ(scaledStat(0, 6, 9, 200), 0);
    EXPECT_EQ(scaledStat(12, 4, 9, 100), 16);
    EXPECT_EQ(scaledStat(std::numeric_limits<int>::max(), 8, 5, 100), -1);
    EXPECT_EQ(scaledStat(12, 4, 0, 100), -1);
}

TEST(World, EveryFloorHasOneReachableExitAndTheFinalStopAlwaysSells)
{
    auto rules = campaign();
    std::set<NodeKind> exits;
    std::set<std::vector<NodeId>> branches;
    for (std::uint64_t seed = 1; seed <= 32; ++seed)
    {
        SCOPED_TRACE(seed);
        rules.seed = seed;
        for (rules.floor = 1; rules.floor <= rules.world.floors; ++rules.floor)
        {
            auto run = std::get<Tower>(Tower::create(rules));
            auto copy = std::get<Tower>(Tower::create(rules));
            EXPECT_EQ(runChecksum(run), runChecksum(copy));
            auto restored = RunArchive::restore(rules, RunArchive::capture(run));
            ASSERT_TRUE(restored);
            EXPECT_EQ(restored->completed(), (rules.floor - 1) * rules.stage.floors.size());
            EXPECT_EQ(runChecksum(*restored), runChecksum(run));
            std::set<NodeId> reachable(rules.entries.begin(), rules.entries.end());
            for (const auto& row : rules.stage.floors)
            {
                for (auto id : row)
                {
                    const auto* node = run.findNode(id);
                    ASSERT_NE(node, nullptr);
                    EXPECT_TRUE(reachable.contains(id));
                    EXPECT_EQ(node->next.empty(), id == NodeId{51});
                    reachable.insert(node->next.begin(), node->next.end());
                }
            }
            branches.insert(run.findNode(11)->next);
            if (rules.floor == 1)
            {
                exits.insert(run.findNode(51)->kind);
            }
            else
            {
                EXPECT_EQ(run.findNode(51)->kind, NodeKind::Boss);
            }
            if (rules.floor == 3)
            {
                for (const auto id : rules.stage.floors.at(3))
                {
                    EXPECT_EQ(run.findNode(id)->kind, NodeKind::Shop);
                }
            }
        }
    }
    EXPECT_GT(branches.size(), 1U);
    EXPECT_EQ(exits, (std::set<NodeKind>{NodeKind::Treasure, NodeKind::Shop, NodeKind::Story}));
    rules.floor = 1;
    rules.world.bossFloors = {2};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(rules)));
    rules.world.bossFloors.push_back(3);
    rules.world.treasureWeight = rules.world.shopWeight = rules.world.storyWeight = 0;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(rules)));
}

TEST(World, RejectsMapFromAnotherSeed)
{
    auto rules = campaign();
    rules.seed = 1;
    auto first = RunArchive::capture(std::get<Tower>(Tower::create(rules)));
    rules.seed = 2;
    const auto second = RunArchive::capture(std::get<Tower>(Tower::create(rules)));
    first.at(2) = second.at(2);
    EXPECT_FALSE(RunArchive::restore(rules, first));
}

TEST(World, WeatherAffectsCampAndOnlyGroundedEnemiesWithoutStacking)
{
    auto rules = campaign();
    auto sunny = rules;
    sunny.world.rainSteps = 0;
    auto wet = std::get<Tower>(Tower::create(rules));
    auto dry = std::get<Tower>(Tower::create(sunny));
    EXPECT_NE(rulesChecksum(rules), rulesChecksum(sunny));
    EXPECT_EQ(wet.findNode(21)->heal, dry.findNode(21)->heal + 5);
    EXPECT_EQ(wet.findNode(21)->seed, dry.findNode(21)->seed);
    EXPECT_EQ(rainRemaining(rules.world, 1, 0), 2U);
    EXPECT_EQ(rainRemaining(rules.world, 1, 1), 1U);
    EXPECT_EQ(rainRemaining(rules.world, 1, 2), 0U);
    EXPECT_EQ(rainRemaining(rules.world, 2, 0), 0U);
    ASSERT_TRUE(wet.enter(11));
    ASSERT_TRUE(dry.enter(11));
    const auto& enemies = wet.battleState()->enemies;
    ASSERT_EQ(enemies.size(), 2U);
    EXPECT_TRUE(enemies[0].rainShield);
    EXPECT_EQ(enemies[0].body.shields, 1);
    EXPECT_FALSE(enemies[1].rainShield);
    EXPECT_EQ(enemies[1].body.shields, 0);
    EXPECT_EQ(dry.battleState()->enemies[0].body.shields, 0);
    auto restored = RunArchive::restore(rules, RunArchive::capture(wet));
    ASSERT_TRUE(restored);
    EXPECT_EQ(runChecksum(wet), runChecksum(*restored));
    EXPECT_EQ(*restored->battleState(), *wet.battleState());
}

TEST(World, LayerScalingUsesCharacterCountAndNodeOverrides)
{
    auto rules = campaign();
    rules.floor = 2;
    rules.seats = 2;
    rules.controllers = {0, 0};
    auto solo = std::get<Tower>(Tower::create(rules));
    ASSERT_TRUE(solo.vote(0, 11));
    const auto& enemies = solo.battleState()->enemies;
    ASSERT_EQ(enemies.size(), 2U);
    EXPECT_EQ(enemies[0].species, Species::Beetle);
    EXPECT_EQ(enemies[1].species, Species::Moth);
    EXPECT_EQ(enemies[0].body.health, 35);
    EXPECT_EQ(enemies[0].body.reactions.size(), 1U);
    EXPECT_EQ(enemies[1].attack, 5);
    rules.controllers = {0, 1};
    auto coop = std::get<Tower>(Tower::create(rules));
    ASSERT_TRUE(coop.vote(0, 11));
    ASSERT_TRUE(coop.vote(1, 11));
    EXPECT_EQ(coop.battleState()->enemies, enemies);
    ASSERT_TRUE(coop.assign({0, 0}));
    EXPECT_EQ(coop.battleState()->enemies, enemies);

    rules.nodes[0].scale = {{1, 100, 100}, {2, 135, 90}};
    auto custom = std::get<Tower>(Tower::create(rules));
    ASSERT_TRUE(custom.vote(0, 11));
    ASSERT_TRUE(custom.vote(1, 11));
    EXPECT_EQ(custom.battleState()->enemies[0].body.health, 24);
    EXPECT_EQ(custom.battleState()->enemies[1].attack, 4);
}

// 使用测试用群攻缩短战斗。地图、奖励、天气、背包容量和归档仍走正式路径。
TEST(World, EveryExitContinuesToMidBossAndFinalBossSurvivesCheckpoints)
{
    auto rules = campaign();
    for (auto& card : rules.cards)
    {
        card.steps = {Attack{1000, 2, Target::AllEnemies}};
        card.cost = 1;
        card.rules.clear();
    }
    for (const auto exit : {NodeKind::Treasure, NodeKind::Story, NodeKind::Shop})
    {
        SCOPED_TRACE(static_cast<int>(exit));
        rules.world.treasureWeight = exit == NodeKind::Treasure;
        rules.world.storyWeight = exit == NodeKind::Story;
        rules.world.shopWeight = exit == NodeKind::Shop;
        auto run = std::get<Tower>(Tower::create(rules));
        for (unsigned step = 0; step < 15; ++step)
        {
            SCOPED_TRACE(step);
            ASSERT_EQ(run.floor(), step / 5 + 1);
            ASSERT_EQ(run.state().phase, RunPhase::Map);
            if (run.hasOverflow())
            {
                ASSERT_TRUE(run.discardGear(0, run.state().inventory.bag.front()));
            }
            ASSERT_FALSE(run.state().choices.empty());
            const auto id = run.state().choices.front();
            const auto kind = run.findNode(id)->kind;
            ASSERT_TRUE(run.enter(id));
            if (kind == NodeKind::Battle || kind == NodeKind::Boss)
            {
                ASSERT_NE(run.battleState(), nullptr);
                if (kind == NodeKind::Boss)
                {
                    const auto& boss = run.battleState()->enemies.front();
                    EXPECT_EQ(boss.body.health, scaledStat(96, 6, run.floor(), 100));
                    EXPECT_EQ(boss.species, Species::King);
                }
                const auto& actor = run.battleState()->characters.front();
                ASSERT_FALSE(actor.hand.empty());
                ASSERT_TRUE(run.submit(Play{actor.id, actor.hand.front().id}).accepted);
                if (step == 14)
                {
                    EXPECT_EQ(run.state().phase, RunPhase::Victory);
                }
                else
                {
                    ASSERT_EQ(run.state().phase, RunPhase::Reward);
                    ASSERT_TRUE(run.reward(std::nullopt));
                }
            }
            if (kind == NodeKind::Story || kind == NodeKind::Shop)
            {
                ASSERT_TRUE(run.choose(0, kind == NodeKind::Story ? 2 : 0));
                ASSERT_TRUE(run.confirm(0));
            }
            auto copy = RunArchive::restore(rules, RunArchive::capture(run));
            ASSERT_TRUE(copy);
            EXPECT_EQ(runChecksum(*copy), runChecksum(run));
            run = std::move(*copy);
            if (step == 4)
            {
                EXPECT_EQ(kind, exit);
                EXPECT_EQ(run.state().inventory.treasures.size(),
                          exit == NodeKind::Treasure ? 1U : 0U);
            }
            if (step == 9)
            {
                EXPECT_EQ(kind, NodeKind::Boss);
                EXPECT_EQ(run.floor(), 3U);
                const auto& items = run.state().inventory.treasures;
                ASSERT_EQ(items.size(), exit == NodeKind::Treasure ? 2U : 1U);
                if (items.size() == 2)
                {
                    EXPECT_NE(items[0], items[1]);
                    EXPECT_EQ(run.openingShields(0), 1);
                    EXPECT_EQ(run.openingEnergy(0), 1);
                }
            }
        }
    }
}
} // namespace
} // namespace milk::application

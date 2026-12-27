#include "TowerFile.hpp"

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"

#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
using namespace milk::battle;
using Tower = milk::application::Run;
constexpr DefinitionId kSting{11};
constexpr DefinitionId kFinisher{87};
constexpr DefinitionId kGuard{19};
constexpr NodeId kGate = 31;
constexpr NodeId kSpring = 8;
constexpr NodeId kDetour = 9;
constexpr NodeId kBoss = 2;
constexpr EnemyId kTarget{74};

RunSetup tower()
{
    RunSetup setup;
    setup.maxHealth = 10;
    setup.energy = 1;
    setup.cards = {{kSting, 1, {Attack{5}}, 0, true},
                   {kFinisher, 1, {Attack{12}}},
                   {kGuard, 1, {Shield{2}}}};
    setup.deck = {kSting, kSting};
    setup.entries = {kGate};
    const Enemy guard{kTarget, Fighter{5, 5}, 4};
    setup.nodes = {{kGate, "关口", NodeKind::Battle, {kSpring, kDetour}, {guard}},
                   {kSpring, "水泉", NodeKind::Rest, {kBoss}, {}, 3},
                   {kDetour, "小径", NodeKind::Battle, {kBoss}, {guard}},
                   {kBoss, "塔顶", NodeKind::Boss, {}, {{kTarget, Fighter{12, 12}, 6}}}};
    return setup;
}

// 不假设角色编号、抽牌顺序或实例编号。只从已经发到手里的牌选择。
Update strike(Tower& run)
{
    const auto& hero = run.battleState()->characters.front();
    return run.submit(Play{hero.id, hero.hand.front().id, kTarget});
}

void passTurn(Tower& run)
{
    ASSERT_NE(run.battleState(), nullptr);
    const auto source = run.battleState()->characters.front().id;
    ASSERT_EQ(run.submit(EndTurn{source}).error, Error::None);
    ASSERT_EQ(run.battleState()->phase, Phase::Grace);
    ASSERT_EQ(run.submit(Expire{run.battleState()->window}).error, Error::None);
    ASSERT_EQ(run.battleState()->phase, Phase::EnemyTurn);
    ASSERT_EQ(run.submit(AdvanceEnemy{}).error, Error::None);
}

TEST(TowerRun, CarriesHealthAndRewardIntoBossBattleThenStopsAtVictory)
{
    Tower run = std::get<Tower>(Tower::create(tower()));
    ASSERT_EQ(run.state().phase, RunPhase::Map);
    EXPECT_EQ(run.state().choices, std::vector<NodeId>{kGate});
    EXPECT_EQ(run.battleState(), nullptr);
    ASSERT_TRUE(run.enter(kGate));
    ASSERT_EQ(run.state().phase, RunPhase::Battle);
    ASSERT_NE(run.battleState(), nullptr);
    const auto source = run.battleState()->characters.front().id;
    ASSERT_EQ(run.submit(EndTurn{source}).error, Error::None);
    ASSERT_EQ(run.submit(UndoEnd{source}).error, Error::None);
    EXPECT_EQ(run.battleState()->turn, 1U);
    ASSERT_NO_FATAL_FAILURE(passTurn(run));
    EXPECT_EQ(run.battleState()->turn, 2U);
    ASSERT_EQ(strike(run).error, Error::None);
    ASSERT_EQ(run.state().phase, RunPhase::Reward);
    EXPECT_EQ(run.state().health, 6);
    ASSERT_NE(run.battleState(), nullptr);
    EXPECT_EQ(run.battleState()->outcome, Outcome::Victory);
    EXPECT_EQ(run.battleState()->characters.front().exhausted.size(), 1U);
    ASSERT_EQ(run.state().rewards.size(), 3U);
    ASSERT_TRUE(run.reward(kFinisher));
    ASSERT_EQ(run.state().phase, RunPhase::Map);
    ASSERT_EQ(run.state().deck.size(), 3U);
    const BattleCard reward = run.state().deck.back();
    EXPECT_EQ(reward.definition, kFinisher);
    EXPECT_TRUE(run.state().rewards.empty());
    EXPECT_EQ(run.battleState(), nullptr);
    EXPECT_EQ(run.state().choices, (std::vector<NodeId>{kSpring, kDetour}));

    ASSERT_TRUE(run.enter(kSpring));
    EXPECT_EQ(run.state().health, 9);
    EXPECT_EQ(run.state().choices, std::vector<NodeId>{kBoss});
    EXPECT_FALSE(run.enter(kDetour));
    ASSERT_TRUE(run.enter(kBoss));
    ASSERT_NE(run.battleState(), nullptr);
    const auto& hero = run.battleState()->characters.front();
    EXPECT_EQ(hero.body.health, 9);
    EXPECT_TRUE(hero.exhausted.empty());
    ASSERT_TRUE(std::ranges::is_permutation(hero.hand, run.state().deck));
    ASSERT_EQ(run.submit(Play{hero.id, reward.id, kTarget}).error, Error::None);
    EXPECT_EQ(run.state().phase, RunPhase::Victory);
    EXPECT_EQ(run.state().path, (std::vector<NodeId>{kGate, kSpring, kBoss}));
    EXPECT_TRUE(run.state().rewards.empty());
    EXPECT_TRUE(run.state().choices.empty());
    EXPECT_FALSE(run.enter(kGate));
    EXPECT_FALSE(run.reward(kGuard));
    EXPECT_FALSE(run.submit(AdvanceEnemy{}).accepted);
}

TEST(TowerRun, SkipsFirstRewardAndTakesADistinctCopyFromTheOtherBranch)
{
    Tower run = std::get<Tower>(Tower::create(tower()));
    const auto startingDeck = run.state().deck;
    ASSERT_TRUE(run.enter(kGate));
    ASSERT_EQ(strike(run).error, Error::None);
    ASSERT_TRUE(run.reward(std::nullopt));
    EXPECT_EQ(run.state().deck, startingDeck);
    ASSERT_TRUE(run.enter(kDetour));
    ASSERT_EQ(strike(run).error, Error::None);
    ASSERT_TRUE(run.reward(kSting));
    ASSERT_EQ(run.state().deck.size(), 3U);
    const auto& deck = run.state().deck;
    EXPECT_EQ(std::ranges::count(deck, kSting, &BattleCard::definition), 3);
    EXPECT_NE(deck[0].id, deck[1].id);
    EXPECT_NE(deck[2].id, deck[0].id);
    EXPECT_NE(deck[2].id, deck[1].id);
    EXPECT_EQ(run.state().choices, std::vector<NodeId>{kBoss});
    EXPECT_EQ(run.state().path, (std::vector<NodeId>{kGate, kDetour}));
}

TEST(TowerRun, DefeatEndsTheRunAndNewRunStartsClean)
{
    Tower run = std::get<Tower>(Tower::create(tower()));
    ASSERT_TRUE(run.enter(kGate));
    ASSERT_EQ(strike(run).error, Error::None);
    ASSERT_TRUE(run.reward(kGuard));
    ASSERT_TRUE(run.enter(kSpring));
    EXPECT_EQ(run.state().health, run.state().maxHealth);
    ASSERT_TRUE(run.enter(kBoss));
    ASSERT_NO_FATAL_FAILURE(passTurn(run));
    ASSERT_NO_FATAL_FAILURE(passTurn(run));
    EXPECT_EQ(run.state().phase, RunPhase::Defeat);
    EXPECT_EQ(run.state().health, 0);
    EXPECT_TRUE(run.state().rewards.empty());
    EXPECT_TRUE(run.state().choices.empty());
    EXPECT_FALSE(run.reward(kGuard));
    EXPECT_FALSE(run.enter(kGate));

    Tower restarted = std::get<Tower>(Tower::create(tower()));
    EXPECT_EQ(restarted.state().phase, RunPhase::Map);
    EXPECT_EQ(restarted.state().health, 10);
    EXPECT_EQ(restarted.state().deck.size(), 2U);
    EXPECT_TRUE(restarted.state().path.empty());
}

TEST(TowerRun, RejectsOutOfOrderCommandsWithoutRerollingOrGrantingTwice)
{
    auto setup = tower();
    setup.cards.push_back({DefinitionId{77}, 1, {Attack{6}}});
    Tower run = std::get<Tower>(Tower::create(setup));
    Tower replay = std::get<Tower>(Tower::create(setup));
    EXPECT_FALSE(run.enter(kBoss));
    EXPECT_FALSE(run.reward(kSting));
    EXPECT_FALSE(run.submit(AdvanceEnemy{}).accepted);
    EXPECT_TRUE(run.state().path.empty());
    ASSERT_TRUE(run.enter(kGate));
    ASSERT_TRUE(replay.enter(kGate));
    EXPECT_FALSE(run.enter(kSpring));
    EXPECT_FALSE(run.reward(kGuard));
    ASSERT_EQ(*run.battleState(), *replay.battleState());
    ASSERT_EQ(strike(run).error, Error::None);
    ASSERT_EQ(strike(replay).error, Error::None);
    ASSERT_EQ(run.state().rewards.size(), 3U);
    EXPECT_FALSE(run.enter(kSpring));
    EXPECT_FALSE(run.submit(AdvanceEnemy{}).accepted);
    EXPECT_FALSE(run.reward(DefinitionId{999}));
    EXPECT_EQ(run.state().rewards, replay.state().rewards);
    const auto picked = run.state().rewards.front();
    ASSERT_TRUE(run.reward(picked));
    EXPECT_FALSE(run.reward(picked));
    EXPECT_FALSE(run.reward(std::nullopt));
    EXPECT_EQ(run.state().deck.size(), 3U);
    EXPECT_FALSE(run.enter(kGate));
    EXPECT_EQ(run.state().path, std::vector<NodeId>{kGate});
}

TEST(TowerRun, DeathReactionAfterLastEnemyFallsStillAllowsContinuingTheRun)
{
    auto setup = tower();
    setup.nodes.front().enemies.front().body.deathDamage = 12;
    Tower run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(kGate));
    ASSERT_EQ(strike(run).error, Error::None);
    ASSERT_EQ(run.state().phase, RunPhase::Reward);
    EXPECT_EQ(run.battleState()->characters.front().body.health, 0);
    ASSERT_TRUE(run.reward(std::nullopt));
    EXPECT_EQ(run.state().health, 1);
    ASSERT_TRUE(run.enter(kDetour));
    EXPECT_EQ(run.battleState()->characters.front().body.health, 1);
}

TEST(TowerRun, RejectsUnreachableNodesCyclesAndUnusableEncountersBeforePlay)
{
    auto setup = tower();
    setup.entries = {kGate, kSpring};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    // 第二个入口同时也是第一个入口的后继。重复访问它不能掩盖没有入口的孤岛。
    setup.nodes[0].next = {kSpring};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.entries = {kGate};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup = tower();
    setup.nodes[1].next = {kGate};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup = tower();
    setup.nodes[1].next = {4321};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup = tower();
    setup.nodes[2].next.clear();
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup = tower();
    setup.nodes.back().enemies.front().body.health = 0;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup = tower();
    setup.deck.push_back(DefinitionId{111});
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
}

// 只读取可见状态。出第一张能支付的牌，单体选择最靠前的存活敌人。
void act(Tower& run, const content::RuleCatalog& catalog)
{
    ASSERT_NE(run.battleState(), nullptr);
    const BattleState& state = *run.battleState();
    if (state.phase == Phase::Grace)
    {
        ASSERT_EQ(run.submit(Expire{state.window}).error, Error::None);
        return;
    }
    if (state.phase == Phase::EnemyTurn)
    {
        ASSERT_EQ(run.submit(AdvanceEnemy{}).error, Error::None);
        return;
    }

    ASSERT_EQ(state.phase, Phase::Choosing);
    const auto& hero = state.characters.front();
    for (const auto& card : hero.hand)
    {
        const auto* definition = catalog.find(card.definition);
        ASSERT_NE(definition, nullptr);
        if (definition->cost > hero.energy)
        {
            continue;
        }
        Play command{hero.id, card.id};
        if (catalog.requiresTarget(card.definition))
        {
            const auto enemy = std::ranges::find_if(state.enemies,
                                                    [](const Enemy& unit)
                                                    {
                                                        return unit.body.health > 0;
                                                    });
            ASSERT_NE(enemy, state.enemies.end());
            command.target = enemy->id;
        }
        ASSERT_EQ(run.submit(command).error, Error::None);
        return;
    }
    FAIL() << "未找到可支付的牌，战斗没有进入结束阶段";
}

// 加载客户端同一套牌与地图。每次都选第一条或最后一条路，两局覆盖全部节点。
TEST(TowerRun, ShippedDataReachesBossVictoryThroughBothBranches)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    const auto error = loader.reload(root / "cards");
    ASSERT_FALSE(error) << error->message;
    const auto catalog = loader.current();
    const auto loaded = game::loadTower(root / "tower.json", *catalog);
    ASSERT_TRUE(std::holds_alternative<RunSetup>(loaded)) << std::get<std::string>(loaded);
    const auto& setup = std::get<RunSetup>(loaded);
    ASSERT_NE(catalog->find(DefinitionId{202}), nullptr);
    EXPECT_TRUE(catalog->find(DefinitionId{202})->exhaust);
    std::set<NodeId> visited;
    for (const bool takeLast : {false, true})
    {
        SCOPED_TRACE(takeLast);
        Tower run = std::get<Tower>(Tower::create(setup));
        for (int step = 0; step < 256 && run.state().phase != RunPhase::Victory; ++step)
        {
            SCOPED_TRACE(step);
            const auto& state = run.state();
            ASSERT_NE(state.phase, RunPhase::Defeat);
            if (state.phase == RunPhase::Map)
            {
                ASSERT_FALSE(state.choices.empty());
                const NodeId node = takeLast ? state.choices.back() : state.choices.front();
                ASSERT_TRUE(run.enter(node));
                visited.insert(node);
            }
            else if (state.phase == RunPhase::Reward)
            {
                ASSERT_FALSE(state.rewards.empty());
                ASSERT_TRUE(run.reward(state.rewards.front()));
            }
            else
            {
                ASSERT_NO_FATAL_FAILURE(act(run, *catalog));
            }
        }
        EXPECT_EQ(run.state().phase, RunPhase::Victory);
        EXPECT_GT(run.state().deck.size(), setup.deck.size());
    }
    EXPECT_EQ(visited.size(), setup.nodes.size());
}
} // namespace
} // namespace milk::application

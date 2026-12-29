#include "TowerFile.hpp"

#include "milk/application/Economy.hpp"
#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"

#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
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

TEST(TowerRun, RetriesAnExpensiveRoundOnceWithoutReplayingTheImmediateDraw)
{
    auto setup = tower();
    setup.handSize = 1;
    setup.deck.assign(3, kSting);
    setup.cards.front().steps = {Draw{1}, Shield{1}, Attack{1, 64}, GainEnergy{1}};
    auto& guard = setup.nodes.front().enemies.front().body;
    guard.reactions.assign(
        64,
        {ReactionKind::Counter, 0, 64, 1, 0, Condition::Always, ReactionEffect::Heal});
    Tower run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(kGate));
    const auto& opening = run.battleState()->characters.front();
    const Play command{opening.id, opening.hand.front().id, kTarget};

    // 每次命中都会触发 64 次自疗。仅反应就用满初始预算，手动续算作为对照。
    auto control = std::get<Battle>(Battle::restore(setup.cards, *run.battleState()));
    auto prefix = control.submit(command);
    ASSERT_TRUE(prefix.accepted);
    ASSERT_EQ(prefix.error, Error::BudgetExceeded);
    ASSERT_EQ(control.state().phase, Phase::Resolving);
    const auto retry = control.submit(RetryResolution{8192});
    ASSERT_EQ(retry.error, Error::None);
    prefix.events.insert(prefix.events.end(), retry.events.begin(), retry.events.end());

    const auto result = run.submit(command);
    ASSERT_TRUE(result.accepted);
    ASSERT_EQ(result.error, Error::None);
    EXPECT_FALSE(result.failedStep);
    EXPECT_FALSE(result.failedAction);
    EXPECT_TRUE(result.failureChain.empty());
    EXPECT_EQ(result.events, prefix.events);
    ASSERT_EQ(*run.battleState(), control.state());
    EXPECT_EQ(run.battleState()->phase, Phase::Choosing);
    EXPECT_EQ(run.battleState()->round, 2U);
    const auto& hero = run.battleState()->characters.front();
    EXPECT_EQ(hero.hand.size(), 1U);
    EXPECT_EQ(hero.drawPile.size(), 1U);
    EXPECT_EQ(hero.exhausted.size(), 1U);
    EXPECT_EQ(hero.body.shields, 1);
    EXPECT_EQ(hero.energy, 1);
}

TEST(TowerRun, KeepsOnlyImmediateEventsAndFinalDiagnosticWhenRetryIsExhausted)
{
    auto setup = tower();
    setup.cards.front().steps = {Shield{1}, Attack{1, 64}, Attack{1, 64}};
    auto& guard = setup.nodes.front().enemies.front().body;
    guard.reactions.assign(
        64,
        {ReactionKind::Counter, 0, 128, 1, 0, Condition::Always, ReactionEffect::Heal});
    Tower run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(kGate));
    const auto result = strike(run);
    ASSERT_TRUE(result.accepted);
    ASSERT_EQ(result.error, Error::BudgetExceeded);
    EXPECT_EQ(result.failedStep, 2U);
    EXPECT_TRUE(result.failedAction);
    EXPECT_FALSE(result.failureChain.empty());
    ASSERT_EQ(result.events.size(), 2U);
    EXPECT_TRUE(std::holds_alternative<Played>(result.events.front()));
    EXPECT_TRUE(std::holds_alternative<StepFinished>(result.events.back()));
    const auto& locked = *run.battleState();
    EXPECT_EQ(locked.phase, Phase::Resolving);
    EXPECT_EQ(locked.enemies.front().body.reactions.front().remaining, 128);
    EXPECT_EQ(locked.characters.front().body.shields, 1);
    EXPECT_EQ(locked.characters.front().energy, 0);
    ASSERT_EQ(locked.pending.size(), 1U);
    EXPECT_EQ(locked.pending.front().results.size(), 1U);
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

TEST(TowerRun, SeatBoundsAndEnemyScalingAreCheckedBeforeTheFirstNode)
{
    auto setup = tower();
    Tower solo = std::get<Tower>(Tower::create(setup));
    EXPECT_EQ(solo.seats(), 1U);
    EXPECT_EQ(&solo.state(0), &solo.state());
    EXPECT_THROW((void)solo.state(1), std::out_of_range);
    EXPECT_FALSE(solo.reward(1, std::nullopt));
    ASSERT_TRUE(solo.enter(kGate));
    EXPECT_EQ(solo.battleState()->enemies.front().body.health, 5);
    EXPECT_EQ(solo.state().deck.back().id, CardId{2});

    setup.seats = 0;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.seats = 3;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.seats = 2;
    auto& boss = setup.nodes.back().enemies.front().body;
    boss.maxHealth = std::numeric_limits<int>::max() / 2 + 1;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    boss.maxHealth = std::numeric_limits<int>::max() / 2;
    Tower pair = std::get<Tower>(Tower::create(setup));
    EXPECT_EQ(pair.seats(), 2U);
    EXPECT_EQ(pair.findNode(kBoss)->enemies.front().body.health, 24);
    EXPECT_EQ(pair.findNode(kBoss)->enemies.front().body.maxHealth, boss.maxHealth * 2);
}

TEST(TowerRun, RuleChecksumIncludesCardStepsDeckAndMapButIgnoresSessionSettings)
{
    auto setup = tower();
    setup.cards.push_back(
        {DefinitionId{45},
         1,
         {Shield{1}, Draw{1}, GainEnergy{2, true}, Heal{3}, Attack{2}, Drain{4}, KillReward{4, 1}},
         -1,
         true});
    const auto original = rulesChecksum(setup);
    setup.seed += 1;
    setup.seats = 2;
    EXPECT_EQ(rulesChecksum(setup), original);
    auto changed = setup;
    std::get<GainEnergy>(changed.cards.back().steps[2]).isTeam = false;
    EXPECT_NE(rulesChecksum(changed), original);
    changed = setup;
    changed.cards.back().priority = 0;
    EXPECT_NE(rulesChecksum(changed), original);
    changed = setup;
    changed.deck.back() = kGuard;
    EXPECT_NE(rulesChecksum(changed), original);
    changed = setup;
    changed.nodes.front().enemies.front().body.reviveHealth = 1;
    EXPECT_NE(rulesChecksum(changed), original);
    changed = setup;
    changed.nodes.front().name = "哨所";
    EXPECT_NE(rulesChecksum(changed), original);
}

TEST(TowerRun, TwoSeatsShareOneBattleAndCommitRewardsOnlyAfterBothChoices)
{
    auto setup = tower();
    setup.seats = 2;
    Tower run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(kGate));
    const auto opening = *run.battleState();
    ASSERT_EQ(opening.characters.size(), 2U);
    const auto& first = opening.characters[0];
    const auto& second = opening.characters[1];
    EXPECT_EQ(first.id, CharacterId{1});
    EXPECT_EQ(second.id, CharacterId{2});
    EXPECT_NE(first.shuffleState, second.shuffleState);
    EXPECT_EQ(first.energy, setup.energy);
    EXPECT_EQ(second.body.maxHealth, setup.maxHealth);
    const CardId card = second.hand.front().id;
    const auto initial = runChecksum(run);
    EXPECT_EQ(run.submit(Play{first.id, card, kTarget}).error, Error::CardNotInHand);
    EXPECT_EQ(*run.battleState(), opening);
    EXPECT_EQ(runChecksum(run), initial);
    ASSERT_TRUE(run.submit(Play{second.id, card, kTarget}).accepted);
    EXPECT_EQ(run.battleState()->pending.size(), 1U);
    EXPECT_NE(runChecksum(run), initial);
    EXPECT_EQ(run.battleState()->enemies.front().body.health, 10);
    ASSERT_TRUE(strike(run).accepted);
    ASSERT_EQ(run.state(1).phase, RunPhase::Reward);

    Tower replay = run;
    Tower skipped = run;
    ASSERT_TRUE(skipped.reward(1, std::nullopt));
    EXPECT_NE(runChecksum(skipped), runChecksum(run));
    EXPECT_FALSE(run.reward(2, kFinisher));
    EXPECT_FALSE(run.reward(1, DefinitionId{99}));
    EXPECT_FALSE(run.rewarded(1));
    ASSERT_TRUE(run.reward(1, kFinisher));
    EXPECT_NE(runChecksum(skipped), runChecksum(run));
    EXPECT_TRUE(run.rewarded(1));
    EXPECT_FALSE(run.rewarded(0));
    EXPECT_FALSE(run.reward(1, std::nullopt));
    EXPECT_FALSE(run.enter(kSpring));
    EXPECT_EQ(run.state(1).deck.size(), setup.deck.size());
    EXPECT_EQ(run.state(1).rewardChoice, kFinisher);
    ASSERT_TRUE(run.reward(0, kFinisher));
    ASSERT_TRUE(replay.reward(0, kFinisher));
    ASSERT_TRUE(replay.reward(1, kFinisher));
    EXPECT_EQ(runChecksum(replay), runChecksum(run));
    std::set<CardId> ids;
    for (std::size_t seat = 0; seat < 2; ++seat)
    {
        const auto& state = run.state(seat);
        EXPECT_EQ(state.phase, RunPhase::Map);
        EXPECT_FALSE(run.rewarded(seat));
        EXPECT_EQ(state.deck.size(), setup.deck.size() + 1);
        EXPECT_EQ(state.deck, replay.state(seat).deck);
        EXPECT_EQ(state.choices, (std::vector<NodeId>{kSpring, kDetour}));
        for (const auto& item : state.deck)
        {
            EXPECT_TRUE(ids.insert(item.id).second);
        }
    }
    ASSERT_TRUE(run.enter(kSpring));
    ASSERT_TRUE(run.enter(kBoss));
    for (std::size_t seat = 0; seat < 2; ++seat)
    {
        const auto& hero = run.battleState()->characters[seat];
        ASSERT_TRUE(run.submit(Play{hero.id, run.state(seat).deck.back().id, kTarget}).accepted);
    }
    EXPECT_EQ(run.state(0).phase, RunPhase::Victory);
    EXPECT_EQ(run.state(1).phase, RunPhase::Victory);
    EXPECT_EQ(run.state(0).path, run.state(1).path);
}

TEST(TowerRun, FallenSeatRecoversForSharedRestAndKeepsItsOwnDeck)
{
    auto setup = tower();
    setup.seats = 2;
    setup.nodes.front().enemies.front().attack = 10;
    setup.deck = {kFinisher};
    Tower run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(kGate));
    ASSERT_TRUE(run.submit(EndTurn{CharacterId{2}}).accepted);
    ASSERT_NO_FATAL_FAILURE(passTurn(run));
    EXPECT_EQ(run.state(0).health, 0);
    EXPECT_EQ(run.state(1).health, 10);
    const auto& ally = run.battleState()->characters[1];
    ASSERT_TRUE(run.submit(Play{ally.id, ally.hand.front().id, kTarget}).accepted);
    ASSERT_TRUE(run.reward(0, std::nullopt));
    EXPECT_EQ(run.state(0).health, 0);
    ASSERT_TRUE(run.reward(1, kGuard));
    EXPECT_EQ(run.state(0).health, 1);
    ASSERT_TRUE(run.enter(kSpring));
    ASSERT_TRUE(run.enter(kBoss));
    const auto& team = run.battleState()->characters;
    EXPECT_EQ(team[0].body.health, 4);
    EXPECT_EQ(team[1].body.health, 10);
    EXPECT_EQ(team[0].hand.size(), 1U);
    EXPECT_EQ(team[1].hand.size(), 2U);
    EXPECT_EQ(run.state(1).deck.back().definition, kGuard);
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

// 与经济专题按同一条路线核账。使用正式卡牌和数值，前面所有商店和战后选牌均跳过。
TEST(TowerRun, LastShopAndRemovalReconcileWithTheEntireShippedExpedition)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    ASSERT_FALSE(loader.reload(root / "cards"));
    const auto catalog = loader.current();
    auto setup = std::get<RunSetup>(game::loadTower(root / "tower.json", *catalog));
    setup.seed = 1;
    setup.avatars = {0};
    auto run = std::get<Tower>(Tower::create(setup));
    for (int floor = 1; floor <= 3; ++floor)
    {
        for (const auto id : {12U, 22U, 32U, 42U, 51U})
        {
            SCOPED_TRACE(floor);
            SCOPED_TRACE(id);
            const bool lastShop = floor == 3 && id == 42;
            ASSERT_TRUE(run.enter(id));
            for (int step = 0; step < 128 && run.state().phase == RunPhase::Battle; ++step)
            {
                ASSERT_NO_FATAL_FAILURE(act(run, *catalog));
            }
            if (run.state().phase == RunPhase::Reward)
            {
                ASSERT_TRUE(run.reward(std::nullopt));
                const auto& bag = run.state().inventory.bag;
                if (run.hasOverflow())
                {
                    ASSERT_TRUE(run.discardGear(0, bag.front()));
                }
                ASSERT_FALSE(bag.empty());
                const auto best = std::ranges::max(bag,
                                                   {},
                                                   [](auto item)
                                                   {
                                                       return gear(item)->damage;
                                                   });
                if (run.attackBonus(0) < gear(best)->damage)
                {
                    ASSERT_TRUE(run.equip(0, best));
                }
            }
            else if (run.state().phase == RunPhase::Shop || run.state().phase == RunPhase::Story)
            {
                if (lastShop)
                {
                    ASSERT_TRUE(run.refresh(0));
                }
                ASSERT_TRUE(run.choose(0, lastShop ? 7 : 0));
                ASSERT_TRUE(run.confirm(0));
                ASSERT_EQ(run.state().phase, RunPhase::Map);
            }
            if ((floor == 1 && id == 12) || lastShop)
            {
                const auto& deck = run.state().deck;
                const auto it = std::ranges::find(deck, DefinitionId{2}, &BattleCard::definition);
                ASSERT_NE(it, deck.end());
                ASSERT_TRUE(run.removeCard(0, it->id));
            }
        }
    }
    ASSERT_EQ(run.state().phase, RunPhase::Victory);
    EXPECT_EQ(run.state().deck.size(), 24U);
    EXPECT_EQ(run.state().deck.back().definition, DefinitionId{411});
    EXPECT_EQ(run.balance(0), 25);
    EXPECT_EQ(run.ledger(),
              (std::vector<GoldChange>{{0, 25, 25, GoldReason::Opening},
                                       {0, 5, 30, GoldReason::Battle},
                                       {0, -12, 18, GoldReason::Removal},
                                       {0, 5, 23, GoldReason::Battle},
                                       {0, 5, 28, GoldReason::Battle},
                                       {0, 5, 33, GoldReason::Battle},
                                       {0, 10, 43, GoldReason::Boss},
                                       {0, 5, 48, GoldReason::Battle},
                                       {0, -2, 46, GoldReason::Refresh},
                                       {0, -9, 37, GoldReason::Purchase},
                                       {0, -12, 25, GoldReason::Removal}}));
}

// 加载客户端同一套牌与地图。每次都选第一条或最后一条路，两局覆盖全部节点。
void playBothBranches(const std::filesystem::path& map, std::size_t avatar = 0)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    const auto error = loader.reload(root / "cards");
    ASSERT_FALSE(error) << error->message;
    const auto catalog = loader.current();
    const auto loaded = game::loadTower(map, *catalog);
    ASSERT_TRUE(std::holds_alternative<RunSetup>(loaded)) << std::get<std::string>(loaded);
    auto setup = std::get<RunSetup>(loaded);
    setup.avatars = {avatar};
    ASSERT_NE(catalog->find(DefinitionId{202}), nullptr);
    EXPECT_TRUE(catalog->find(DefinitionId{202})->exhaust);
    std::set<NodeId> visited;
    for (const bool takeLast : {false, true})
    {
        SCOPED_TRACE(takeLast);
        Tower run = std::get<Tower>(Tower::create(setup));
        const auto initialSize = run.state().deck.size();
        for (int step = 0; step < 256 && run.state().phase != RunPhase::Victory; ++step)
        {
            SCOPED_TRACE(step);
            const auto& state = run.state();
            ASSERT_NE(state.phase, RunPhase::Defeat);
            if (state.phase == RunPhase::Map)
            {
                const auto& bag = state.inventory.bag;
                if (run.hasOverflow())
                {
                    ASSERT_FALSE(bag.empty());
                    const auto weakest = std::ranges::min(bag,
                                                          {},
                                                          [](auto id)
                                                          {
                                                              return gear(id)->damage;
                                                          });
                    ASSERT_TRUE(run.discardGear(0, weakest));
                }
                if (!bag.empty())
                {
                    const auto best = std::ranges::max(bag,
                                                       {},
                                                       [](auto id)
                                                       {
                                                           return gear(id)->damage;
                                                       });
                    if (gear(best)->damage > run.attackBonus(0))
                    {
                        ASSERT_TRUE(run.equip(0, best));
                    }
                }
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
            else if (state.phase == RunPhase::Shop || state.phase == RunPhase::Story)
            {
                const auto& options = run.findNode(state.path.back())->options;
                ASSERT_FALSE(options.empty());
                const auto affordable =
                    std::ranges::find_if(options,
                                         [&](const auto& choice)
                                         {
                                             return choice.price <= run.balance(0);
                                         });
                ASSERT_TRUE(run.choose(0, affordable == options.end() ? 0 : affordable->id));
                ASSERT_TRUE(run.confirm(0));
                ASSERT_FALSE(run.conflict());
            }
            else
            {
                ASSERT_NO_FATAL_FAILURE(act(run, *catalog));
            }
        }
        EXPECT_EQ(run.state().phase, RunPhase::Victory);
        EXPECT_GT(run.state().deck.size(), initialSize);
    }
    EXPECT_EQ(visited.size(), setup.nodes.size());
}
TEST(TowerRun, LegacyFourFloorMapReachesBossVictoryThroughBothBranches)
{
    playBothBranches(std::filesystem::path{MILK_CONTENT_DIR}.parent_path() /
                     "tests/lan/TowerV1.json");
}

TEST(TowerRun, LegacyTenCardMapStillReachesBossVictoryOnBothBranches)
{
    playBothBranches(std::filesystem::path{MILK_CONTENT_DIR}.parent_path() /
                     "tests/lan/TowerV2.json");
}

TEST(TowerRun, ShippedDataReachesBossVictoryThroughBothBranches)
{
    for (std::size_t avatar = 0; avatar < 5; ++avatar)
    {
        SCOPED_TRACE(avatar);
        ASSERT_NO_FATAL_FAILURE(
            playBothBranches(std::filesystem::path{MILK_CONTENT_DIR} / "tower.json", avatar));
    }
}
} // namespace
} // namespace milk::application

#include "TowerFile.hpp"

#include "milk/application/Archive.hpp"
#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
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
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
using namespace milk::battle;
using Tower = milk::application::Run;
constexpr DefinitionId kStrike{1}, kGift{2};
static_assert(!std::is_convertible_v<NodeId, std::uint32_t>);
static_assert(!std::is_convertible_v<CharacterId, NodeId>);
static_assert(!std::is_convertible_v<EnemyId, NodeId>);
static_assert(!std::is_convertible_v<CardId, NodeId>);
static_assert(!std::is_convertible_v<DefinitionId, NodeId>);
static_assert(!std::is_convertible_v<ActionId, NodeId>);

RunSetup branching()
{
    RunSetup s;
    s.seed = 12345;
    s.stage.chapter = 7;
    s.stage.templateId = 61;
    s.stage.maxAttempts = 4;
    s.entries = {11, 12};
    s.stage.floors = {{11, 12}, {21, 22}, {31}};
    s.cards = {{kStrike, 1, {Attack{20}}}, {kGift, 1, {Shield{2}}}};
    s.deck = {kStrike};
    s.energy = 1;
    const Enemy guard{EnemyId{1}, Fighter{5, 5}, 3};
    s.nodes = {{11, "山口", NodeKind::Battle, {21, 22}, {guard}},
               {12, "河谷", NodeKind::Battle, {21, 22}, {guard}},
               {21, "营地", NodeKind::Rest, {31}, {}, 5},
               {22, "渡口", NodeKind::Battle, {31}, {guard}},
               {31, "峰顶", NodeKind::Boss, {}, {guard}}};
    return s;
}

TEST(Stage, V1SeedVectorsAndIndependentStreamsSurviveRejectedMoves)
{
    const auto setup = branching();
    Tower first = std::get<Tower>(Tower::create(setup));
    EXPECT_EQ(first.findNode(11)->seed, 10403319313755124739ULL);
    EXPECT_EQ(first.findNode(11)->encounterState, 17889444339247104303ULL);
    EXPECT_EQ(first.findNode(21)->seed, 14612222022882431841ULL);
    const auto baseline = runChecksum(first);
    EXPECT_FALSE(first.enter(31));
    EXPECT_EQ(runChecksum(first), baseline);
    ASSERT_TRUE(first.enter(11));
    EXPECT_EQ(first.battleState()->characters.front().shuffleState, 14899869834411266823ULL);
    EXPECT_EQ(first.battleState()->targetState, 16009804838853338731ULL);
    auto alternate = setup;
    auto& start = alternate.nodes.front();
    start.encounters = {{88, start.enemies}, {17, start.enemies}};
    start.enemies.clear();
    Tower second = std::get<Tower>(Tower::create(alternate));
    EXPECT_FALSE(second.findNode(11)->revealed);
    EXPECT_TRUE(second.findNode(11)->enemies.empty());
    ASSERT_TRUE(second.enter(11));
    const auto chosen = *second.findNode(11);
    EXPECT_TRUE(chosen.revealed);
    EXPECT_NE(chosen.encounterState, first.findNode(11)->encounterState);
    EXPECT_EQ(*first.battleState(), *second.battleState());
    ASSERT_TRUE(first.submit(Play{CharacterId{1}, CardId{1}, EnemyId{1}}).accepted);
    ASSERT_TRUE(second.submit(Play{CharacterId{1}, CardId{1}, EnemyId{1}}).accepted);
    EXPECT_EQ(first.state().rewards, second.state().rewards);
    EXPECT_EQ(first.state().rewardState, second.state().rewardState);
    EXPECT_NE(first.state().rewardState, 0U);
    const auto snapshot = runChecksum(second);
    EXPECT_FALSE(second.reward(DefinitionId{999}));
    EXPECT_EQ(runChecksum(second), snapshot);
    ASSERT_TRUE(second.reward(std::nullopt));
    EXPECT_EQ(second.findNode(11)->encounterId, chosen.encounterId);
}

TEST(Stage, RandomTargetResumesWithoutAdvancingTheDeckOrEncounterStream)
{
    auto setup = branching();
    setup.energy = 3;
    setup.handSize = 3;
    setup.deck.assign(3, kStrike);
    setup.cards[0].steps = {Attack{1, 1, Target::RandomEnemy}};
    setup.nodes.front().enemies.push_back({EnemyId{2}, Fighter{5, 5}, 1});
    auto tower = std::get<Tower>(Tower::create(setup));
    EXPECT_EQ(runChecksum(tower), legacyRunChecksum(tower));
    ASSERT_TRUE(tower.enter(11));
    const auto* state = tower.battleState();
    const auto cursor = state->targetState;
    const auto shuffle = state->characters.front().shuffleState;
    const auto encounter = tower.findNode(11)->encounterState;
    const auto strike = [](Tower& run)
    {
        const auto& hero = run.battleState()->characters.front();
        return run.submit(Play{hero.id, hero.hand.front().id}).accepted;
    };
    ASSERT_TRUE(strike(tower));
    ASSERT_NE(tower.battleState()->targetState, cursor);
    EXPECT_NE(runChecksum(tower), legacyRunChecksum(tower));
    auto resumed = RunArchive::restore(setup, RunArchive::capture(tower));
    ASSERT_TRUE(resumed);
    EXPECT_EQ(runChecksum(*resumed), runChecksum(tower));
    ASSERT_TRUE(strike(tower));
    ASSERT_TRUE(strike(*resumed));
    EXPECT_EQ(runChecksum(*resumed), runChecksum(tower));
    EXPECT_EQ(tower.battleState()->characters.front().shuffleState, shuffle);
    EXPECT_EQ(tower.findNode(11)->encounterState, encounter);
    const auto& enemies = tower.battleState()->enemies;
    ASSERT_EQ(enemies.size(), 2U);
    EXPECT_EQ(enemies[0].body.health + enemies[1].body.health, 8);
}

TEST(Stage, EncounterEligibilityDependsOnTeamHealthAtFirstEntry)
{
    auto setup = branching();
    setup.stage.floors.clear();
    setup.nodes[0].enemies.front().attack = 20;
    auto& ferry = setup.nodes[3];
    ferry.encounters = {{1, ferry.enemies}, {2, {{EnemyId{1}, Fighter{3, 3}, 1}}, 1, 50}};
    ferry.enemies.clear();
    auto fresh = std::get<Tower>(Tower::create(setup));
    auto wounded = fresh;
    ASSERT_TRUE(fresh.enter(11));
    ASSERT_TRUE(wounded.enter(11));
    ASSERT_TRUE(wounded.submit(EndTurn{CharacterId{1}}).accepted);
    ASSERT_TRUE(wounded.submit(Expire{wounded.battleState()->window}).accepted);
    ASSERT_TRUE(wounded.submit(AdvanceEnemy{}).accepted);
    ASSERT_EQ(wounded.state().health, 20);
    for (auto* run : {&fresh, &wounded})
    {
        ASSERT_TRUE(run->submit(Play{CharacterId{1}, CardId{1}, EnemyId{1}}).accepted);
        ASSERT_TRUE(run->reward(std::nullopt));
        EXPECT_TRUE(run->findNode(22)->enemies.empty());
        ASSERT_TRUE(run->enter(22));
    }
    EXPECT_EQ(fresh.findNode(22)->encounterId, 1U);
    EXPECT_EQ(wounded.findNode(22)->encounterId, 2U);
    EXPECT_EQ(fresh.battleState()->enemies.front().body.health, 5);
    EXPECT_EQ(wounded.battleState()->enemies.front().body.health, 3);
    setup.nodes[3].encounters.front().maxHealthPercent = 80;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
}

TEST(Stage, EveryRouteConstraintRetriesAndPreferenceCanYield)
{
    auto setup = branching();
    setup.stage.requirements = {{NodeKind::Rest, 1, true}};
    GenerationReport report;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup, &report)));
    EXPECT_EQ(report.attempts, 4U);
    EXPECT_EQ(report.selectedAttempt, 0U);
    EXPECT_EQ(report.chapter, 7U);
    EXPECT_EQ(report.seed, 12345U);
    EXPECT_NE(report.failure.find("每条路径"), std::string::npos);
    setup.stage.requirements.front().preferred = true;
    setup.stage.requirements.push_back({NodeKind::Rest, 1, false});
    ASSERT_TRUE(std::holds_alternative<Tower>(Tower::create(setup, &report)));
    EXPECT_EQ(report.attempts, 4U);
    EXPECT_EQ(report.selectedAttempt, 1U);
    EXPECT_EQ(report.missedPreferences, 1U);
    EXPECT_TRUE(report.failure.empty());
    setup.stage.algorithm = 2;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.stage.algorithm = 1;
    setup.stage.floors[1][0] = 11;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
}

TEST(Stage, LayoutChangesAcrossSeedsAndEveryPublishedNodeRemainsReachable)
{
    auto setup = branching();
    setup.stage.shuffleFloors = {2};
    std::set<std::vector<NodeId>> roads;
    std::set<NodeKind> kinds;
    for (std::uint64_t seed = 0; seed < 64; ++seed)
    {
        setup.seed = seed;
        const auto tower = std::get<Tower>(Tower::create(setup));
        auto copy = setup;
        std::ranges::reverse(copy.stage.floors[1]);
        std::ranges::reverse(copy.nodes[0].next);
        const auto replay = std::get<Tower>(Tower::create(copy));
        EXPECT_EQ(replay.generation(), tower.generation());
        EXPECT_EQ(runChecksum(replay), runChecksum(tower));
        roads.insert(tower.findNode(11)->next);
        kinds.insert(tower.findNode(21)->kind);
        std::set<NodeId> reached(setup.entries.begin(), setup.entries.end());
        for (const auto& node : tower.nodes())
        {
            EXPECT_TRUE(reached.contains(node.id));
            EXPECT_EQ(node.next.empty(), node.kind == NodeKind::Boss);
            reached.insert(node.next.begin(), node.next.end());
        }
        EXPECT_EQ(reached.size(), setup.nodes.size());
    }
    EXPECT_GT(roads.size(), 1U);
    EXPECT_GT(kinds.size(), 1U);
}

TEST(Stage, ScalePolicyAppliesOnceToEachEnemyAndKeepsOpeningSizeAfterTakeover)
{
    auto setup = branching();
    setup.seats = 2;
    setup.scale = {{1, 150, 50, 1, 1}, {2, 300, 200, 2, 2}};
    setup.nodes.front().scale = {{1, 125, 50, 1, 1}};
    setup.nodes.front().enemies.push_back({EnemyId{8}, Fighter{8, 8}, 5});
    auto tower = std::get<Tower>(Tower::create(setup));
    EXPECT_EQ(tower.findNode(31)->enemies.front().body.maxHealth, 15);
    ASSERT_TRUE(tower.assign({0, 0}));
    EXPECT_EQ(tower.generation().startingCharacters, 2U);
    EXPECT_EQ(tower.findNode(31)->enemies.front().attack, 6);
    ASSERT_TRUE(tower.enter(11));
    ASSERT_EQ(tower.battleState()->enemies.size(), 1U);
    EXPECT_EQ(tower.battleState()->enemies.front().body.health, 7);
    EXPECT_EQ(tower.battleState()->enemies.front().attack, 2);
    ASSERT_TRUE(tower.submit(Play{CharacterId{1}, CardId{1}, EnemyId{1}}).accepted);
    ASSERT_TRUE(tower.submit(Play{CharacterId{2}, CardId{2}, EnemyId{1}}).accepted);
    ASSERT_EQ(tower.state().phase, RunPhase::Reward);
    EXPECT_EQ(tower.state().rewards.size(), 1U);
    EXPECT_EQ(tower.state(1).rewards.size(), 1U);
    setup.scale[1].attackPercent = std::numeric_limits<int>::max();
    setup.nodes.back().enemies.front().attack = 101;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
}

RunSetup village()
{
    auto setup = branching();
    setup.seats = 2;
    setup.mode.maxCharacters = 5;
    setup.mode.startingGold = 10;
    setup.mode.teamGold = 15;
    setup.mode.route = {VoteMethod::Plurality};
    setup.stage.floors = {{11, 12}, {31}};
    setup.nodes = {{11, "小铺", NodeKind::Shop, {31}},
                   {12, "许愿", NodeKind::Story, {31}},
                   setup.nodes.back()};
    setup.nodes[0].options = {{1, "限购", 7, ResourceOwner::Personal, 1, kGift},
                              {2, "共享", 10, ResourceOwner::Team, 0, kGift},
                              {3, "许愿", 0, ResourceOwner::Team, 0, {}, 0, 12, 1, 2}};
    setup.nodes[1].options = {{1, "全员", 10, ResourceOwner::Team, 0, kGift},
                              {2, "个人", 0, ResourceOwner::Personal, 0, {}, 0, 8}};
    setup.nodes[1].decision = VotePolicy{VoteMethod::Plurality, VoteUnit::Character};
    return setup;
}

TEST(Decision, OneParticipantGetsOneRouteVoteEvenWhenControllingMostSeats)
{
    auto setup = village();
    setup.seats = 5;
    setup.controllers = {0, 0, 0, 0, 1};
    auto tower = std::get<Tower>(Tower::create(setup));
    EXPECT_EQ(tower.avatars(), (std::vector<std::size_t>{0, 1, 2, 3, 4}));
    EXPECT_FALSE(tower.enter(12));
    ASSERT_TRUE(tower.vote(2, 12));
    EXPECT_EQ(tower.state(3).routeVote, 12U);
    ASSERT_TRUE(tower.vote(4, 11));
    EXPECT_EQ(tower.state().phase, RunPhase::Shop);
    auto byCharacter = setup;
    byCharacter.mode.route.unit = VoteUnit::Character;
    auto second = std::get<Tower>(Tower::create(byCharacter));
    for (std::size_t i = 0; i < 5; ++i)
    {
        ASSERT_TRUE(second.vote(i, i == 4 ? 11 : 12));
    }
    EXPECT_EQ(second.state().phase, RunPhase::Story);
    setup.controllers = {0, 0};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.controllers = {0, 0, 0, 0, 0};
    setup.mode.allowDuplicates = false;
    setup.avatars = {0, 1, 2, 3, 0};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.avatars = {0, 1, 2, 3, 4};
    ASSERT_TRUE(std::holds_alternative<Tower>(Tower::create(setup)));
}

TEST(Decision, ConflictingPurchasesCanBeRevisedAndRetriedWithoutDoubleSpending)
{
    auto tower = std::get<Tower>(Tower::create(village()));
    ASSERT_TRUE(tower.vote(1, 11));
    EXPECT_FALSE(tower.vote(0, 31));
    ASSERT_TRUE(tower.vote(0, 11));
    ASSERT_TRUE(tower.choose(0, 1));
    ASSERT_TRUE(tower.confirm(0));
    EXPECT_FALSE(tower.choose(0, 2));
    ASSERT_TRUE(tower.confirm(0, false));
    ASSERT_TRUE(tower.choose(1, 1));
    ASSERT_TRUE(tower.confirm(1));
    ASSERT_TRUE(tower.confirm(0));
    EXPECT_TRUE(tower.conflict());
    EXPECT_EQ(tower.state().deck.size(), 1U);
    EXPECT_EQ(tower.state().gold, 10);
    EXPECT_FALSE(tower.state(1).confirmed);
    ASSERT_TRUE(tower.choose(0, 2));
    ASSERT_TRUE(tower.choose(1, 2));
    ASSERT_TRUE(tower.confirm(0));
    ASSERT_TRUE(tower.confirm(1));
    EXPECT_TRUE(tower.conflict());
    EXPECT_EQ(tower.teamGold(), 15);
    ASSERT_TRUE(tower.choose(0, 1));
    ASSERT_TRUE(tower.confirm(1));
    ASSERT_TRUE(tower.confirm(0));
    EXPECT_FALSE(tower.conflict());
    EXPECT_EQ(tower.state().phase, RunPhase::Map);
    EXPECT_EQ(tower.teamGold(), 5);
    EXPECT_EQ(tower.state().gold, 3);
    EXPECT_EQ(tower.state(1).gold, 10);
    EXPECT_EQ(tower.state().deck.back().definition, kGift);
    EXPECT_NE(tower.state().deck.back().id, tower.state(1).deck.back().id);
    EXPECT_FALSE(tower.confirm(0));
    EXPECT_EQ(tower.teamGold(), 5);
}

TEST(Decision, TakeoverReopensBallotAndCharacterVoteChargesTeamOnlyOnce)
{
    auto tower = std::get<Tower>(Tower::create(village()));
    ASSERT_TRUE(tower.vote(0, 11));
    EXPECT_FALSE(tower.assign({0, 2}));
    ASSERT_TRUE(tower.assign({0, 0}));
    EXPECT_EQ(tower.controlVersion(), 2U);
    EXPECT_FALSE(tower.state().routeVote);
    ASSERT_TRUE(tower.vote(1, 12));
    ASSERT_TRUE(tower.choose(0, 2));
    ASSERT_TRUE(tower.confirm(0));
    EXPECT_EQ(tower.state().phase, RunPhase::Story);
    ASSERT_TRUE(tower.choose(1, 1));
    ASSERT_TRUE(tower.confirm(1));
    EXPECT_EQ(tower.teamGold(), 5);
    EXPECT_EQ(tower.state(1).deck.back().definition, kGift);
    EXPECT_EQ(tower.state().deck.back().definition, kGift);
}

TEST(Decision, ModeWeightsAndSoloFilteringApplyBeforeOptionsAreRevealed)
{
    auto setup = village();
    setup.mode.route.weights = {2, 1};
    auto tower = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(tower.vote(0, 12));
    ASSERT_TRUE(tower.vote(1, 11));
    EXPECT_EQ(tower.state().phase, RunPhase::Story);
    setup.controllers = {0, 0};
    auto solo = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(solo.vote(1, 11));
    EXPECT_EQ(solo.findNode(11)->options.size(), 2U);
    EXPECT_FALSE(solo.choose(1, 3));
    ASSERT_TRUE(solo.choose(1, 0));
    ASSERT_TRUE(solo.confirm(1));
    ASSERT_TRUE(solo.assign({0, 1}));
    EXPECT_FALSE(solo.state(1).confirmed);
    EXPECT_EQ(solo.state(1).option, 0U);
    EXPECT_EQ(solo.findNode(11)->options.size(), 2U);
    EXPECT_FALSE(solo.choose(1, 3));
}

TEST(Decision, ModeSeparatesParticipantAndCharacterLimitsFromTakeover)
{
    auto setup = village();
    setup.mode.minParticipants = 2;
    setup.mode.maxParticipants = 2;
    setup.mode.minCharacters = 3;
    setup.mode.maxCharacters = 3;
    setup.mode.avatarCount = 3;
    setup.mode.allowDuplicates = false;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.seats = 4;
    setup.controllers = {0, 0, 1, 1};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.seats = 3;
    setup.controllers = {1, 1, 1};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.controllers = {0, 1, 2};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.controllers = {1, 1, 0};
    setup.avatars = {1, 1, 0};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.avatars = {2, 1, 0};
    auto tower = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(tower.assign({0, 0, 0}));
    auto resumed = RunArchive::restore(setup, RunArchive::capture(tower));
    ASSERT_TRUE(resumed);
    EXPECT_EQ(resumed->avatars(), setup.avatars);
    ASSERT_TRUE(resumed->vote(2, 11));
    EXPECT_EQ(resumed->state().phase, RunPhase::Shop);
    setup.mode.maxCharacters = 4;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.mode.allowDuplicates = true;
    EXPECT_TRUE(std::holds_alternative<Tower>(Tower::create(setup)));
}

TEST(Decision, ControlChangesCannotLeaveANodeWithOnlyIneligibleVoters)
{
    auto setup = village();
    setup.seats = 3;
    setup.mode.maxParticipants = 3;
    setup.mode.route.weights = {1, 0, 0};
    const std::vector<std::size_t> observers{1, 2, 2};
    auto tower = std::get<Tower>(Tower::create(setup));
    const auto before = runChecksum(tower);
    EXPECT_FALSE(tower.assign(observers));
    EXPECT_EQ(runChecksum(tower), before);
    EXPECT_FALSE(tower.vote(1, 11));
    ASSERT_TRUE(tower.assign({2, 2, 2}));
    ASSERT_TRUE(tower.vote(0, 11));
    EXPECT_EQ(tower.state().phase, RunPhase::Shop);
    setup.controllers = observers;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    auto& story = setup.nodes[1];
    story.options.front().next = 10;
    story.branches = {{10, "后续", {{11, "离开"}}, setup.mode.route}};
    setup.mode.route.weights.clear();
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup.controllers.clear();
    auto second = std::get<Tower>(Tower::create(setup));
    EXPECT_FALSE(second.assign(observers));
}

TEST(Decision, UnanimousVoteResetsOnDisagreementAndRulesHashExcludesSessionParameters)
{
    auto setup = village();
    setup.mode.route.method = VoteMethod::Unanimous;
    auto tower = std::get<Tower>(Tower::create(setup));
    const auto initial = runChecksum(tower);
    ASSERT_TRUE(tower.vote(0, 11));
    EXPECT_NE(runChecksum(tower), initial);
    ASSERT_TRUE(tower.vote(1, 12));
    EXPECT_TRUE(tower.conflict());
    EXPECT_FALSE(tower.state(1).routeVote);
    ASSERT_TRUE(tower.vote(0, 12));
    ASSERT_TRUE(tower.vote(1, 12));
    EXPECT_EQ(tower.state().phase, RunPhase::Story);
    const auto hash = rulesChecksum(setup);
    setup.controllers = {0, 0};
    setup.avatars = {2, 3};
    EXPECT_EQ(rulesChecksum(setup), hash);
    setup.nodes[0].options.front().price++;
    EXPECT_NE(rulesChecksum(setup), hash);
    setup.nodes[0].options.front().price--;
    setup.mode.route.method = VoteMethod::Host;
    EXPECT_NE(rulesChecksum(setup), hash);
}

TEST(Decision, TransfersRequireExplicitPermissionAndAlwaysConserveGold)
{
    constexpr auto kPersonal = ResourceOwner::Personal;
    constexpr auto kTeam = ResourceOwner::Team;
    auto setup = village();
    auto blocked = std::get<Tower>(Tower::create(setup));
    EXPECT_FALSE(blocked.transfer(0, kPersonal, kPersonal, 1, 1));
    EXPECT_FALSE(blocked.transfer(0, kPersonal, kTeam, 0, 1));
    EXPECT_FALSE(blocked.transfer(0, kTeam, kPersonal, 0, 1));
    const auto original = rulesChecksum(setup);
    setup.mode.transfers.deposit = true;
    EXPECT_NE(rulesChecksum(setup), original);
    auto deposits = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(deposits.transfer(1, kPersonal, kTeam, 1, 6));
    EXPECT_EQ(deposits.state(1).gold, 4);
    EXPECT_EQ(deposits.teamGold(), 21);
    EXPECT_FALSE(deposits.transfer(1, kTeam, kPersonal, 1, 6));
    EXPECT_FALSE(deposits.transfer(0, kPersonal, kPersonal, 1, 1));
    setup.mode.transfers = {true, true, true};
    auto run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.transfer(0, kPersonal, kPersonal, 1, 7));
    ASSERT_TRUE(run.transfer(1, kPersonal, kTeam, 1, 10));
    ASSERT_TRUE(run.transfer(0, kTeam, kPersonal, 0, 5));
    ASSERT_TRUE(run.assign({0, 0}));
    EXPECT_EQ(run.state(0).gold, 8);
    EXPECT_EQ(run.state(1).gold, 7);
    EXPECT_EQ(run.teamGold(), 20);
    const auto accepted = runChecksum(run);
    EXPECT_FALSE(run.transfer(0, kPersonal, kPersonal, 0, 1));
    EXPECT_FALSE(run.transfer(0, kPersonal, kPersonal, 1, 9));
    EXPECT_FALSE(run.transfer(0, kPersonal, kPersonal, 2, 1));
    EXPECT_FALSE(run.transfer(2, kPersonal, kPersonal, 1, 1));
    EXPECT_FALSE(run.transfer(0, kTeam, kTeam, 0, 1));
    EXPECT_FALSE(run.transfer(0, kTeam, kPersonal, 1, 1));
    EXPECT_FALSE(run.transfer(0, kPersonal, kTeam, 1, 1));
    EXPECT_FALSE(run.transfer(0, kPersonal, kTeam, 0, -1));
    EXPECT_FALSE(run.transfer(0, kPersonal, kTeam, 0, 0));
    EXPECT_EQ(runChecksum(run), accepted);
    ASSERT_TRUE(run.vote(0, 11));
    EXPECT_FALSE(run.transfer(0, kPersonal, kPersonal, 1, 1));
    setup.mode.teamGold = std::numeric_limits<int>::max();
    auto full = std::get<Tower>(Tower::create(setup));
    EXPECT_FALSE(full.transfer(0, kPersonal, kTeam, 0, 1));
    EXPECT_EQ(full.state().gold, 10);
    EXPECT_EQ(full.teamGold(), std::numeric_limits<int>::max());
}

TEST(Decision, RefreshClearsUnconfirmedSelectionsAndResumesTheNextDraw)
{
    auto setup = village();
    auto& shop = setup.nodes.front();
    shop.offerCount = 2;
    shop.refresh = {3, ResourceOwner::Team, 2};
    auto tower = std::get<Tower>(Tower::create(setup));
    EXPECT_FALSE(tower.canRefresh(0));
    ASSERT_TRUE(tower.vote(0, 11));
    ASSERT_TRUE(tower.vote(1, 11));
    auto& node = *tower.findNode(11);
    ASSERT_EQ(node.offerPool.size(), 3U);
    ASSERT_EQ(node.options.size(), 2U);
    auto old = node.options;
    ASSERT_TRUE(tower.choose(0, node.options.front().id));
    ASSERT_TRUE(tower.confirm(0));
    const auto frozen = runChecksum(tower);
    EXPECT_FALSE(tower.canRefresh(1));
    EXPECT_FALSE(tower.refresh(1));
    EXPECT_EQ(runChecksum(tower), frozen);
    ASSERT_TRUE(tower.confirm(0, false));
    EXPECT_FALSE(tower.refresh(2));
    ASSERT_TRUE(tower.refresh(1));
    EXPECT_FALSE(tower.state(0).option);
    EXPECT_EQ(tower.teamGold(), 12);
    EXPECT_EQ(tower.state(1).gold, 10);
    EXPECT_EQ(node.refreshCount, 1U);
    EXPECT_FALSE(
        std::ranges::is_permutation(node.options, old, {}, &NodeOption::id, &NodeOption::id));
    auto saved = RunArchive::restore(setup, RunArchive::capture(tower));
    ASSERT_TRUE(saved);
    EXPECT_EQ(runChecksum(*saved), runChecksum(tower));
    ASSERT_TRUE(tower.refresh(0));
    ASSERT_TRUE(saved->refresh(0));
    EXPECT_EQ(runChecksum(*saved), runChecksum(tower));
    EXPECT_FALSE(tower.refresh(0));
    EXPECT_EQ(node.refreshCount, 2U);
    EXPECT_EQ(tower.teamGold(), 9);
}

TEST(Decision, PersonalRefreshHonorsTheRevealedPoolAndAvailableBalance)
{
    auto setup = village();
    auto& shop = setup.nodes.front();
    shop.offerCount = 2;
    shop.refresh = {6, ResourceOwner::Personal, 2};
    setup.controllers = {0, 0};
    auto solo = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(solo.vote(0, 11));
    EXPECT_EQ(solo.findNode(11)->offerPool.size(), 2U);
    EXPECT_FALSE(solo.refresh(0));
    ASSERT_TRUE(solo.assign({0, 1}));
    EXPECT_FALSE(solo.refresh(0));
    EXPECT_EQ(solo.state().gold, 10);
    setup.controllers.clear();
    auto tower = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(tower.vote(0, 11));
    ASSERT_TRUE(tower.vote(1, 11));
    ASSERT_TRUE(tower.refresh(1));
    EXPECT_EQ(tower.state(0).gold, 10);
    EXPECT_EQ(tower.state(1).gold, 4);
    EXPECT_EQ(tower.teamGold(), 15);
    EXPECT_FALSE(tower.refresh(1));
    ASSERT_TRUE(tower.refresh(0));
    EXPECT_EQ(tower.state(0).gold, 4);
}

TEST(Decision, StoryCanSwitchFromBallotToIndividualStagesWithoutChangingTheRoute)
{
    auto setup = village();
    auto& story = setup.nodes[1];
    story.options.front().next = 10;
    story.branches = {{10, "回声", {{11, "继续"}, {12, "离开"}}}, {20, "终点", {{21, "告别"}}}};
    story.branches.front().options[0].next = 20;
    story.branches.front().options[0].gold = 2;
    auto tower = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(tower.vote(0, 12));
    ASSERT_TRUE(tower.vote(1, 12));
    ASSERT_TRUE(tower.choose(0, 1));
    ASSERT_TRUE(tower.choose(1, 2));
    ASSERT_TRUE(tower.confirm(0));
    ASSERT_TRUE(tower.confirm(1));
    const auto& node = *tower.findNode(12);
    EXPECT_EQ(tower.state().phase, RunPhase::Story);
    EXPECT_EQ(node.storyStep, 10U);
    EXPECT_EQ(node.name, "回声");
    EXPECT_FALSE(node.decision);
    EXPECT_EQ(tower.teamGold(), 5);
    EXPECT_EQ(tower.state().deck.back().definition, kGift);
    EXPECT_EQ(tower.state(1).deck.back().definition, kGift);
    EXPECT_FALSE(tower.state().option);
    EXPECT_FALSE(tower.state(1).confirmed);
    EXPECT_FALSE(tower.choose(0, 1));
    ASSERT_TRUE(tower.choose(0, 11));
    ASSERT_TRUE(tower.choose(1, 12));
    ASSERT_TRUE(tower.confirm(0));
    ASSERT_TRUE(tower.confirm(1));
    EXPECT_TRUE(tower.conflict());
    EXPECT_EQ(tower.state(0).gold, 10);
    EXPECT_EQ(tower.state(1).gold, 10);
    EXPECT_EQ(node.storyStep, 10U);
    auto saved = RunArchive::restore(setup, RunArchive::capture(tower));
    ASSERT_TRUE(saved);
    for (auto* current : {&tower, &*saved})
    {
        ASSERT_TRUE(current->choose(1, 11));
        ASSERT_TRUE(current->confirm(0));
        ASSERT_TRUE(current->confirm(1));
        EXPECT_EQ(current->findNode(12)->storyStep, 20U);
        EXPECT_EQ(current->state(0).gold, 12);
        EXPECT_EQ(current->state(1).gold, 12);
        ASSERT_TRUE(current->choose(0, 21));
        ASSERT_TRUE(current->choose(1, 0));
        ASSERT_TRUE(current->confirm(1));
        ASSERT_TRUE(current->confirm(0));
        EXPECT_EQ(current->state().phase, RunPhase::Map);
        EXPECT_EQ(current->state().path, (std::vector<NodeId>{12}));
        EXPECT_EQ(current->state().choices, (std::vector<NodeId>{31}));
    }
    EXPECT_EQ(runChecksum(*saved), runChecksum(tower));
}

TEST(Decision, RejectsBrokenStoryGraphsAndInvalidRefreshPolicies)
{
    auto setup = village();
    const auto original = rulesChecksum(setup);
    auto& story = setup.nodes[1];
    story.branches = {{10, "孤岛", {{11, "继续"}}}};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    story.options.front().next = 10;
    EXPECT_NE(rulesChecksum(setup), original);
    ASSERT_TRUE(std::holds_alternative<Tower>(Tower::create(setup)));
    auto& option = story.branches.front().options.front();
    option.next = 10;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    option.next = 20;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    option.next = 0;
    option.minParticipants = 2;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    option.minParticipants = 1;
    auto& shop = setup.nodes.front();
    shop.refresh = {3, ResourceOwner::Personal, 2};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    shop.offerCount = 2;
    ASSERT_TRUE(std::holds_alternative<Tower>(Tower::create(setup)));
    shop.refresh.price = 0;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    shop.refresh.price = 1;
    shop.options.front().next = 10;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
}

TEST(Stage, ShippedTowerLoadsEveryModeAndEncounterDeclaration)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    ASSERT_FALSE(loader.reload(root / "cards"));
    auto setup = std::get<RunSetup>(game::loadTower(root / "tower.json", *loader.current()));
    EXPECT_TRUE(setup.mode.transfers.betweenCharacters);
    EXPECT_FALSE(setup.mode.transfers.deposit);
    EXPECT_FALSE(setup.mode.transfers.withdraw);
    EXPECT_EQ(setup.mode.maxCharacters, 5U);
    EXPECT_EQ(setup.mode.maxParticipants, 2U);
    EXPECT_EQ(setup.stage.floors.size(), 5U);
    ASSERT_EQ(setup.nodes[3].refresh.limit, 2U);
    EXPECT_EQ(setup.nodes[3].refresh.price, 2);
    ASSERT_EQ(setup.nodes[5].branches.size(), 1U);
    EXPECT_EQ(setup.nodes[5].options.front().next, setup.nodes[5].branches.front().id);
    ASSERT_EQ(setup.nodes[4].encounters.size(), 3U);
    const auto& reactions = setup.nodes[4].encounters[1].enemies.front().body.reactions;
    ASSERT_EQ(reactions.size(), 1U);
    EXPECT_EQ(reactions.front().kind, ReactionKind::Counter);
    EXPECT_EQ(reactions.front().remaining, 1);
    EXPECT_EQ(reactions.front().condition, Condition::Damaged);
    EXPECT_EQ(reactions.front().effect, ReactionEffect::Damage);
    const auto original = rulesChecksum(setup);
    auto changed = setup;
    auto& rule = changed.nodes[4].encounters[1].enemies.front().body.reactions.front();
    rule.condition = Condition::Always;
    EXPECT_NE(rulesChecksum(changed), original);
    rule.condition = Condition::Damaged;
    rule.effect = ReactionEffect::Heal;
    EXPECT_NE(rulesChecksum(changed), original);
    setup.seats = 5;
    setup.controllers = {0, 0, 0, 1, 1};
    auto tower = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(tower.vote(0, 12));
    ASSERT_TRUE(tower.vote(3, 11));
    EXPECT_EQ(tower.state().path.front(), 12U);
    ASSERT_EQ(tower.battleState()->characters.size(), 5U);
}
} // namespace
} // namespace milk::application

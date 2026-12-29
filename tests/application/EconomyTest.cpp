#include "milk/application/Economy.hpp"
#include "milk/application/Archive.hpp"
#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <utility>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
using namespace battle;
using Tower = milk::application::Run;
constexpr DefinitionId kCard{402};
constexpr EnemyId kEnemy{1};

RunSetup market()
{
    RunSetup setup;
    setup.seats = 3;
    setup.controllers = {0, 0, 1};
    setup.mode.maxCharacters = 5;
    setup.mode.startingGold = 20;
    setup.mode.transfers.betweenCharacters = true;
    setup.economy = {true, 5, 10, 12, 1};
    setup.cards = {{kCard, 1, {Attack{4, 3}}}};
    setup.deck.assign(7, kCard);
    setup.entries = {11, 12};
    setup.nodes = {{11, "小铺", NodeKind::Shop, {31}},
                   {12, "许愿", NodeKind::Story, {31}},
                   {31, "出口", NodeKind::Boss, {}, {{kEnemy, Fighter{100, 100}}}}};
    setup.nodes[0].options = {{1, "新牌", 12, ResourceOwner::Personal, 1, kCard},
                              {2, "补给", 10},
                              {3, "便携补给", 8}};
    setup.nodes[1].options = {{1, "一起许愿", 10, ResourceOwner::Personal, 0, kCard, 6},
                              {2, "拾起星露", 0, ResourceOwner::Personal, 0, kCard, 0, 8}};
    setup.nodes[1].decision = VotePolicy{VoteMethod::Plurality, VoteUnit::Character};
    return setup;
}

void chooseAll(Tower& run, const std::vector<std::uint32_t>& choices)
{
    ASSERT_EQ(choices.size(), run.seats());
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        ASSERT_TRUE(run.choose(i, choices[i]));
        ASSERT_TRUE(run.confirm(i));
    }
}

TEST(Economy, AggregatesBeforeChargingAndRejectsWholeConflictingGroup)
{
    const auto setup = market();
    auto run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(11));
    const auto entries = run.ledger();
    ASSERT_NO_FATAL_FAILURE(chooseAll(run, {1, 2, 0}));
    ASSERT_TRUE(run.conflict());
    EXPECT_EQ(run.ledger(), entries);
    EXPECT_EQ(orderTotals(run), (std::vector<std::int64_t>{22, 0}));
    EXPECT_EQ(run.balance(0), 20);
    EXPECT_EQ(run.balance(1), 20);
    EXPECT_EQ(run.balance(2), 20);
    EXPECT_EQ(run.state(0).deck.size(), 7U);
    ASSERT_NO_FATAL_FAILURE(chooseAll(run, {1, 0, 1}));
    ASSERT_TRUE(run.conflict());
    EXPECT_EQ(run.ledger(), entries);
    ASSERT_NO_FATAL_FAILURE(chooseAll(run, {1, 3, 0}));
    EXPECT_FALSE(run.conflict());
    EXPECT_EQ(run.wallets(), (std::vector<int>{0, 20}));
    EXPECT_EQ(run.state(0).deck.size(), 8U);
    EXPECT_FALSE(run.confirm(0));
    ASSERT_TRUE(run.assign({1, 0, 1}));
    const auto copy = RunArchive::restore(setup, RunArchive::capture(run));
    ASSERT_TRUE(copy);
    EXPECT_EQ(copy->balance(0), 20);
    EXPECT_EQ(copy->balance(1), 0);
    EXPECT_EQ(copy->ledger(), run.ledger());
}

TEST(Economy, SameBatchGainsCannotFundPurchasesAndTeamRoutesAreRejected)
{
    auto setup = market();
    setup.nodes[0].options[1].price = 22;
    setup.nodes[0].options[2].price = 0;
    setup.nodes[0].options[2].gold = 5;
    auto run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(11));
    ASSERT_NO_FATAL_FAILURE(chooseAll(run, {2, 3, 0}));
    EXPECT_TRUE(run.conflict());
    EXPECT_EQ(run.wallets(), (std::vector<int>{20, 20}));
    setup.nodes[0].options[1].owner = ResourceOwner::Team;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
    setup = market();
    setup.mode.teamGold = 1;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(setup)));
}

TEST(Economy, StoryGivesOncePerPlayerAndChargesOnlyAConsentingSponsor)
{
    auto setup = market();
    auto run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(12));
    auto other = run;
    ASSERT_NO_FATAL_FAILURE(chooseAll(run, {2, 2, 1}));
    EXPECT_EQ(run.wallets(), (std::vector<int>{28, 28}));
    for (std::size_t i = 0; i < run.seats(); ++i)
    {
        EXPECT_EQ(run.state(i).deck.size(), 8U);
    }
    ASSERT_TRUE(other.assign({1, 1, 0}));
    ASSERT_NO_FATAL_FAILURE(chooseAll(other, {1, 1, 2}));
    EXPECT_EQ(other.wallets(), (std::vector<int>{20, 10}));
    EXPECT_EQ(other.ledger().back(), (GoldChange{1, -10, 10, GoldReason::Story}));
    for (std::size_t i = 0; i < other.seats(); ++i)
    {
        EXPECT_EQ(other.state(i).deck.size(), 8U);
    }
}

TEST(Economy, WalletFollowsBoundPlayerAcrossTakeoverAndRefresh)
{
    auto setup = market();
    setup.nodes[0].offerCount = 2;
    setup.nodes[0].refresh = {2, ResourceOwner::Personal, 2};
    auto run = std::get<Tower>(Tower::create(setup));
    constexpr auto personal = ResourceOwner::Personal;
    EXPECT_FALSE(run.transfer(0, personal, personal, 1, 3));
    EXPECT_FALSE(run.transfer(0, personal, ResourceOwner::Team, 0, 3));
    ASSERT_TRUE(run.transfer(0, personal, personal, 2, 3));
    EXPECT_EQ(run.wallets(), (std::vector<int>{17, 23}));
    ASSERT_TRUE(run.enter(11));
    ASSERT_TRUE(run.refresh(1));
    EXPECT_EQ(run.wallets(), (std::vector<int>{15, 23}));
    ASSERT_TRUE(run.choose(0, 0));
    ASSERT_TRUE(run.confirm(0));
    EXPECT_FALSE(run.bindPlayers({0, 0}));
    ASSERT_TRUE(run.bindPlayers({1, 0}));
    EXPECT_FALSE(run.state().confirmed);
    ASSERT_TRUE(run.assign({0, 0, 0}));
    ASSERT_TRUE(run.refresh(1));
    EXPECT_EQ(run.wallets(), (std::vector<int>{15, 21}));
    EXPECT_EQ(run.balance(0), 21);
    EXPECT_EQ(run.balance(2), 21);
    auto restored = RunArchive::restore(setup, RunArchive::capture(run));
    ASSERT_TRUE(restored);
    ASSERT_TRUE(restored->assign({0, 0, 1}));
    EXPECT_EQ(restored->balance(2), 15);
}

TEST(Economy, WeaponOrderPaysImmediatelyAndCannotRepeatAfterRefreshTransferOrRecovery)
{
    auto setup = market();
    setup.entries = {11};
    setup.nodes[0].offerCount = 2;
    setup.nodes[0].refresh = {2, ResourceOwner::Personal, 2};
    setup.nodes[1] = setup.nodes[0];
    setup.nodes[1].id = 12;
    setup.nodes[0].next = {12};
    auto run = std::get<Tower>(Tower::create(setup));
    EXPECT_FALSE(run.buyGear(0, 1));
    ASSERT_TRUE(run.enter(11));
    EXPECT_FALSE(run.buyGear(0, 0));
    EXPECT_FALSE(run.buyGear(0, 257));
    EXPECT_FALSE(run.buyGear(3, 1));
    ASSERT_TRUE(run.choose(2, 0));
    ASSERT_TRUE(run.confirm(2));
    EXPECT_EQ(run.gearOffer(0, 1), GearOffer::Locked);
    EXPECT_FALSE(run.buyGear(0, 1));
    ASSERT_TRUE(run.confirm(2, false));
    ASSERT_TRUE(run.buyGear(0, 1));
    EXPECT_EQ(run.wallets(), (std::vector<int>{12, 20}));
    EXPECT_EQ(run.ledger().back(), (GoldChange{0, -8, 12, GoldReason::Purchase}));
    EXPECT_EQ(run.attackBonus(0), 0);
    EXPECT_EQ(run.gearOffer(1, 3), GearOffer::InsufficientGold);
    EXPECT_FALSE(run.buyGear(1, 3));
    EXPECT_TRUE(run.state(1).inventory.bag.empty());
    ASSERT_TRUE(run.refresh(2));
    ASSERT_TRUE(run.assign({1, 0, 1}));
    auto restored = RunArchive::restore(setup, RunArchive::capture(run));
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->gearOffer(0, 2), GearOffer::Purchased);
    EXPECT_FALSE(restored->buyGear(0, 2));
    ASSERT_TRUE(restored->buyGear(1, 2));
    EXPECT_EQ(restored->wallets(), (std::vector<int>{0, 18}));
    ASSERT_NO_FATAL_FAILURE(chooseAll(*restored, {0, 0, 0}));
    ASSERT_EQ(restored->state().inventory.bag.size(), 1U);
    const auto item = restored->state().inventory.bag.front();
    ASSERT_TRUE(restored->equip(0, item));
    EXPECT_EQ(restored->attackBonus(0), 2);
    ASSERT_TRUE(restored->enter(12));
    EXPECT_EQ(restored->gearOffer(1, 1), GearOffer::Full);
    EXPECT_FALSE(restored->buyGear(1, 1));
    ASSERT_TRUE(restored->buyGear(0, 3));
    EXPECT_EQ(restored->balance(0), 2);
    EXPECT_EQ(restored->attackBonus(0), 2);
    ASSERT_EQ(restored->state().inventory.bag.size(), 1U);
    EXPECT_NE(restored->state().inventory.bag.front(), item);
    ASSERT_TRUE(RunArchive::restore(setup, RunArchive::capture(*restored)));
}

TEST(Economy, RemovedCardIdsAreNotReusedAfterPurchaseAndReload)
{
    auto setup = market();
    setup.seats = 1;
    setup.controllers = {0};
    setup.mode.startingGold = 24;
    auto run = std::get<Tower>(Tower::create(setup));
    const auto id = run.state().deck.at(2).id;
    ASSERT_TRUE(run.removeCard(0, id));
    EXPECT_FALSE(run.removeCard(0, id));
    EXPECT_EQ(run.balance(0), 12);
    ASSERT_TRUE(run.enter(11));
    ASSERT_NO_FATAL_FAILURE(chooseAll(run, {1}));
    ASSERT_EQ(run.state().deck.size(), 7U);
    EXPECT_EQ(run.state().deck.back().id, CardId{8});
    EXPECT_EQ(run.balance(0), 0);
    EXPECT_FALSE(run.removeCard(0, CardId{1}));
    const auto copy = RunArchive::restore(setup, RunArchive::capture(run));
    ASSERT_TRUE(copy);
    EXPECT_EQ(copy->state().deck, run.state().deck);
    EXPECT_EQ(copy->state().inventory.removed, (std::vector{id}));
    EXPECT_EQ(copy->ledger(), run.ledger());
    setup.mode.startingGold = 80;
    auto limited = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(limited.removeCard(0, CardId{1}));
    ASSERT_TRUE(limited.removeCard(0, CardId{2}));
    EXPECT_FALSE(limited.removeCard(0, CardId{3}));
    EXPECT_EQ(limited.state().deck.size(), 5U);
}

RunSetup training()
{
    auto setup = market();
    setup.seats = 1;
    setup.controllers = {0};
    setup.entries = {11};
    setup.nodes[0] = {11, "前哨", NodeKind::Battle, {12}, {{kEnemy, Fighter{8, 8}}}};
    setup.nodes[1] = {12, "营地", NodeKind::Battle, {31}, {{kEnemy, Fighter{8, 8}}}};
    return setup;
}

void defeatEnemy(Tower& run)
{
    ASSERT_NE(run.battleState(), nullptr);
    for (std::size_t i = 0; i < run.seats(); ++i)
    {
        const auto& hero = run.battleState()->characters[i];
        ASSERT_TRUE(run.submit(Play{hero.id, hero.hand.front().id, kEnemy}).accepted);
    }
    ASSERT_EQ(run.state().phase, RunPhase::Reward);
}

TEST(Economy, PaymentAndDropAreIndependentOfPickingCardsOrReconnecting)
{
    auto setup = training();
    setup.seats = 3;
    setup.controllers = {0, 0, 1};
    auto run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(11));
    ASSERT_NO_FATAL_FAILURE(defeatEnemy(run));
    ASSERT_TRUE(run.reward(1, std::nullopt));
    auto copy = RunArchive::restore(setup, RunArchive::capture(run));
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy->reward(0, std::nullopt));
    ASSERT_TRUE(copy->reward(2, kCard));
    EXPECT_FALSE(copy->reward(2, kCard));
    EXPECT_EQ(copy->wallets(), (std::vector<int>{25, 25}));
    ASSERT_EQ(copy->state(0).inventory.bag.size(), 1U);
    const auto item = copy->state(0).inventory.bag.front();
    EXPECT_FALSE(copy->equip(1, item));
    EXPECT_TRUE(copy->equip(0, item));
    EXPECT_EQ(copy->attackBonus(1), 0);
    EXPECT_GT(copy->attackBonus(0), 0);
}

TEST(Economy, WeaponSwapAtCapacityRemovesOldBonusAndOverflowBlocksTravel)
{
    const auto setup = training();
    auto run = std::get<Tower>(Tower::create(setup));
    ASSERT_TRUE(run.enter(11));
    ASSERT_NO_FATAL_FAILURE(defeatEnemy(run));
    ASSERT_TRUE(run.reward(std::nullopt));
    ASSERT_EQ(run.state().inventory.bag.size(), 1U);
    const auto first = run.state().inventory.bag.front();
    EXPECT_EQ(run.attackBonus(0), 0);
    ASSERT_TRUE(run.equip(0, first));
    ASSERT_TRUE(run.enter(12));
    EXPECT_FALSE(run.equip(0, 0));
    ASSERT_NO_FATAL_FAILURE(defeatEnemy(run));
    ASSERT_TRUE(run.reward(std::nullopt));
    ASSERT_EQ(run.state().inventory.bag.size(), 1U);
    const auto second = run.state().inventory.bag.front();
    ASSERT_TRUE(run.equip(0, second));
    EXPECT_EQ(run.state().inventory.bag, (std::vector{first}));
    EXPECT_EQ(run.attackBonus(0), gear(second)->damage);
    auto equipped = run;
    ASSERT_TRUE(run.equip(0, 0));
    EXPECT_TRUE(run.hasOverflow());
    EXPECT_EQ(run.attackBonus(0), 0);
    EXPECT_FALSE(run.enter(31));
    auto restored = RunArchive::restore(setup, RunArchive::capture(run));
    ASSERT_TRUE(restored);
    ASSERT_TRUE(restored->discardGear(0, second));
    EXPECT_FALSE(restored->discardGear(0, second));
    EXPECT_FALSE(restored->hasOverflow());
    for (auto* branch : {&equipped, &*restored})
    {
        ASSERT_TRUE(branch->enter(31));
        const auto& actor = branch->battleState()->characters.front();
        ASSERT_TRUE(branch->submit(Play{actor.id, actor.hand.front().id, kEnemy}).accepted);
        const auto hp = branch->battleState()->enemies.front().body.health;
        EXPECT_EQ(hp, 100 - 12 - branch->attackBonus(0));
    }
}

TEST(Economy, TreasureDoesNotFillGearSlotsAndItsScopeSurvivesFloorChange)
{
    auto setup = market();
    setup.entries = {11};
    setup.nodes[0].next = {12};
    setup.stage.floors = {{11}, {12}, {31}};
    setup.world.floors = 2;
    setup.world.bossFloors = {2};
    setup.world.shopWeight = 0;
    setup.world.storyWeight = 0;
    std::set<std::uint32_t> seen;
    for (std::uint64_t seed = 1; seed <= 32 && seen.size() < 2; ++seed)
    {
        setup.seed = seed;
        auto run = std::get<Tower>(Tower::create(setup));
        for (auto node : {11, 12})
        {
            ASSERT_TRUE(run.enter(node));
            ASSERT_NO_FATAL_FAILURE(chooseAll(run, {0, 0, 0}));
        }
        ASSERT_TRUE(run.enter(31));
        ASSERT_EQ(run.floor(), 2U);
        auto copy = RunArchive::restore(setup, RunArchive::capture(run));
        ASSERT_TRUE(copy);
        std::size_t owner = 0;
        std::size_t held = 0;
        for (std::size_t i = 0; i < copy->seats(); ++i)
        {
            const auto& inventory = copy->state(i).inventory;
            EXPECT_TRUE(inventory.bag.empty());
            EXPECT_EQ(inventory.weapon, 0U);
            if (!inventory.treasures.empty())
            {
                owner = i;
                held += inventory.treasures.size();
            }
        }
        ASSERT_EQ(held, 1U);
        const auto id = copy->state(owner).inventory.treasures.front();
        seen.insert(id);
        const auto* item = treasure(id);
        ASSERT_NE(item, nullptr);
        for (auto node : {11, 12})
        {
            ASSERT_TRUE(copy->enter(node));
            ASSERT_NO_FATAL_FAILURE(chooseAll(*copy, {0, 0, 0}));
        }
        ASSERT_TRUE(copy->enter(31));
        for (std::size_t i = 0; i < copy->seats(); ++i)
        {
            const bool receives = item->team || i == owner;
            const auto& actor = copy->battleState()->characters[i];
            EXPECT_EQ(actor.body.shields, receives ? item->shields : 0);
            EXPECT_EQ(actor.energy, setup.energy + (receives ? item->energy : 0));
        }
        auto next = RunArchive::restore(setup, RunArchive::capture(*copy));
        ASSERT_TRUE(next);
        EXPECT_EQ(*next->battleState(), *copy->battleState());
    }
    EXPECT_EQ(seen.size(), 2U);
}
} // namespace
} // namespace milk::application

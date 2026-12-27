#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>

namespace milk::battle
{
namespace
{
constexpr CharacterId kFirst{4};
constexpr CharacterId kSecond{1};
constexpr EnemyId kEnemy{3};
constexpr DefinitionId kSelf{1};
constexpr DefinitionId kTeam{2};
constexpr Play kFirstPlay{kFirst, CardId{1}, kEnemy};
constexpr Play kSecondPlay{kSecond, CardId{2}, kEnemy};

BattleSetup twoSeats()
{
    Character first{kFirst};
    first.hand = {{kFirstPlay.card, kSelf}, {CardId{3}, kSelf}};
    Character second{kSecond};
    second.hand = {{kSecondPlay.card, kTeam}, {CardId{4}, kTeam}};
    return {{{kSelf, 1, {Attack{2}}}, {kTeam, 1, {Attack{3}}}}, {first, second}, {Enemy{kEnemy}}};
}

// TURN-01 两张牌都预留最后一点费用，统一结算完毕后再决定是否结束。
TEST(PlayerTurn, KeepsBothSeatsOpenAfterEnergyGains)
{
    auto setup = twoSeats();
    setup.cards[0].steps.push_back(GainEnergy{2});
    setup.cards[1].steps.push_back(GainEnergy{1, true});
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(kSecondPlay).error, Error::None);
    EXPECT_EQ(battle.state().characters[1].energy, 0);
    EXPECT_EQ(battle.state().characters[0].energy, 1);
    EXPECT_EQ(battle.state().enemies[0].body.health, 20);
    ASSERT_EQ(battle.submit(kFirstPlay).error, Error::None);
    EXPECT_EQ(battle.state().characters[0].energy, 3);
    EXPECT_EQ(battle.state().characters[1].energy, 1);
    EXPECT_EQ(battle.state().enemies[0].body.health, 15);
    EXPECT_EQ(battle.state().turn, 1U);
    EXPECT_EQ(battle.state().round, 2U);
    EXPECT_EQ(battle.state().firstSeat, 0U);
    EXPECT_EQ(battle.state().phase, Phase::Choosing);
    EXPECT_TRUE(battle.canAct(kFirst));
    EXPECT_TRUE(battle.canAct(kSecond));
}

// TURN-02 上一轮花光费用，零费功能牌仍可出。最后一张结清后才免缓冲。
TEST(PlayerTurn, PlaysFreeCardBeforeAutomaticTurnEnd)
{
    auto setup = twoSeats();
    setup.characters.resize(1);
    setup.characters[0].hand.back().definition = kTeam;
    setup.cards[1] = {kTeam, 0, {Shield{1}}};
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(kFirstPlay).error, Error::None);
    EXPECT_EQ(battle.state().characters[0].energy, 0);
    EXPECT_TRUE(battle.canAct(kFirst));
    ASSERT_EQ(battle.submit(Play{kFirst, CardId{3}}).error, Error::None);
    EXPECT_EQ(battle.state().characters[0].body.shields, 1);
    EXPECT_EQ(battle.state().phase, Phase::EnemyTurn);
}

// TURN-03 旧计时器在下一次缓冲期间到达，此时仅校验阶段不足以拒绝它。
TEST(PlayerTurn, UndoInvalidatesPreviousGraceWindow)
{
    auto setup = twoSeats();
    setup.characters[1].energy = 0;
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(EndTurn{kFirst}).error, Error::None);
    ASSERT_EQ(battle.state().phase, Phase::Grace);
    const std::uint64_t oldWindow = battle.state().window;
    ASSERT_EQ(battle.submit(UndoEnd{kFirst}).error, Error::None);
    EXPECT_TRUE(battle.canAct(kFirst));
    ASSERT_EQ(battle.submit(EndTurn{kFirst}).error, Error::None);
    const BattleState waiting = battle.state();
    ASSERT_EQ(waiting.phase, Phase::Grace);
    EXPECT_NE(waiting.window, oldWindow);
    EXPECT_EQ(battle.submit(Expire{oldWindow}).error, Error::StaleWindow);
    EXPECT_EQ(battle.state(), waiting);
    ASSERT_EQ(battle.submit(Expire{waiting.window}).error, Error::None);
    EXPECT_EQ(battle.state().phase, Phase::EnemyTurn);
}

TEST(PlayerTurn, ImmediateTeamEffectReactivatesAnIdleSeatInTheSameRound)
{
    auto setup = twoSeats();
    setup.characters[1].energy = 0;
    setup.cards[0].steps = {GainEnergy{1, true}};
    Battle battle = std::get<Battle>(Battle::create(setup));
    EXPECT_FALSE(battle.canAct(kSecond));
    ASSERT_EQ(battle.submit(Play{kFirst, kFirstPlay.card}).error, Error::None);
    EXPECT_EQ(battle.state().round, 1U);
    EXPECT_EQ(battle.state().characters[1].energy, 1);
    EXPECT_TRUE(battle.canAct(kFirst));
    EXPECT_TRUE(battle.canAct(kSecond));
    EXPECT_TRUE(battle.state().pending.empty());
    ASSERT_EQ(battle.submit(kSecondPlay).error, Error::None);
    EXPECT_EQ(battle.state().enemies[0].body.health, 20);
    ASSERT_EQ(battle.submit(Skip{kFirst}).error, Error::None);
    EXPECT_EQ(battle.state().enemies[0].body.health, 17);
}

TEST(PlayerTurn, UndoEndDoesNotFreeTheReservedAttackSlot)
{
    auto setup = twoSeats();
    setup.characters[0].energy = 2;
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(kFirstPlay).error, Error::None);
    ASSERT_EQ(battle.submit(EndTurn{kFirst}).error, Error::None);
    ASSERT_EQ(battle.submit(UndoEnd{kFirst}).error, Error::None);
    EXPECT_FALSE(battle.canAct(kFirst));
    const BattleState locked = battle.state();
    EXPECT_EQ(battle.submit(Play{kFirst, CardId{3}, kEnemy}).error, Error::NotAvailable);
    EXPECT_EQ(battle.state(), locked);
    ASSERT_EQ(battle.submit(kSecondPlay).error, Error::None);
    EXPECT_EQ(battle.state().enemies[0].body.health, 15);
    EXPECT_TRUE(battle.canAct(kFirst));
}

TEST(PlayerTurn, SkippingRepeatedlyDoesNotEndTheTurnOrRotateFirstSeat)
{
    Battle battle = std::get<Battle>(Battle::create(twoSeats()));
    for (std::uint64_t round = 1; round <= 3; ++round)
    {
        ASSERT_EQ(battle.submit(Skip{kSecond}).error, Error::None);
        EXPECT_FALSE(battle.canAct(kSecond));
        ASSERT_EQ(battle.submit(Skip{kFirst}).error, Error::None);
        EXPECT_EQ(battle.state().phase, Phase::Choosing);
        EXPECT_EQ(battle.state().turn, 1U);
        EXPECT_EQ(battle.state().round, round + 1);
        EXPECT_EQ(battle.state().firstSeat, 0U);
        EXPECT_TRUE(battle.canAct(kFirst));
        EXPECT_TRUE(battle.canAct(kSecond));
    }
}

TEST(PlayerTurn, RotatesInitiativeOnlyAfterEnemyPhase)
{
    Battle battle = std::get<Battle>(Battle::create(twoSeats()));
    ASSERT_EQ(battle.submit(kFirstPlay).error, Error::None);
    ASSERT_EQ(battle.submit(kSecondPlay).error, Error::None);
    ASSERT_EQ(battle.state().phase, Phase::EnemyTurn);
    ASSERT_EQ(battle.submit(AdvanceEnemy{}).error, Error::None);
    EXPECT_EQ(battle.state().turn, 2U);
    EXPECT_EQ(battle.state().round, 1U);
    EXPECT_EQ(battle.state().firstSeat, 1U);
    EXPECT_EQ(battle.state().characters[0].body.health, 19);
    EXPECT_EQ(battle.state().characters[1].body.health, 20);
    EXPECT_TRUE(battle.canAct(kFirst));
    EXPECT_TRUE(battle.canAct(kSecond));
}
} // namespace
} // namespace milk::battle

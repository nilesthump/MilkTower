#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <variant>
#include <vector>

namespace milk::battle
{
namespace
{
constexpr CharacterId kHero{1};
constexpr DefinitionId kCombo{1};
constexpr CardId kMixed{1};
constexpr EnemyId kEnemy{1};
constexpr Play kPlay{kHero, kMixed, kEnemy};

BattleSetup opening()
{
    Character hero{kHero};
    hero.hand = {{kMixed, kCombo}};
    hero.drawPile = {{CardId{2}, kCombo}, {CardId{3}, kCombo}, {CardId{4}, kCombo}};
    return {{{kCombo, 1, {Draw{2}, Attack{3, 2}}}}, {hero}, {Enemy{kEnemy}}};
}

void expectRejected(Battle& battle, const Command& command, Error error)
{
    const BattleState before = battle.state();
    const Update update = battle.submit(command);
    EXPECT_EQ(update.error, error);
    EXPECT_FALSE(update.accepted);
    EXPECT_TRUE(update.events.empty());
    EXPECT_EQ(battle.state(), before);
}

TEST(BattleValidation, RejectsFutureReferencesAndInvalidEffects)
{
    const std::vector<std::vector<Step>> invalid{{},
                                                 {Attack{1, 0}},
                                                 {Attack{-1}},
                                                 {Draw{0}},
                                                 {Shield{-1}},
                                                 {Attack{1, 1, static_cast<Target>(8)}},
                                                 {Drain{1}, Attack{4}},
                                                 {Draw{2}, KillReward{0, 1}}};
    for (const auto& steps : invalid)
    {
        auto setup = opening();
        setup.cards[0].steps = steps;
        EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidDefinition);
    }
    auto duplicated = opening();
    duplicated.cards.push_back(duplicated.cards.front());
    EXPECT_EQ(std::get<Error>(Battle::create(duplicated)), Error::InvalidDefinition);
}

TEST(BattleValidation, RejectsUnknownOrRepeatedIdentities)
{
    auto setup = opening();
    setup.characters[0].discard = {{kMixed, kCombo}};
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
    setup.characters[0].discard = {{CardId{5}, DefinitionId{9}}};
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
    setup = opening();
    setup.characters.push_back(Character{kHero});
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
    setup = opening();
    setup.enemies.push_back(Enemy{kEnemy});
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
    setup = opening();
    setup.firstSeat = 1;
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
}

TEST(BattleValidation, RejectsInvalidInputBeforeReservingOrDrawing)
{
    auto setup = opening();
    setup.cards.push_back({DefinitionId{2}, 2, {Attack{1}}});
    setup.characters[0].hand.push_back({CardId{5}, DefinitionId{2}});
    Battle battle = std::get<Battle>(Battle::create(setup));
    expectRejected(battle, Play{CharacterId{88}, kMixed, kEnemy}, Error::UnknownCharacter);
    expectRejected(battle, Play{kHero, CardId{2}, kEnemy}, Error::CardNotInHand);
    expectRejected(battle, Play{kHero, CardId{5}, kEnemy}, Error::InsufficientEnergy);
    expectRejected(battle, Play{kHero, kMixed}, Error::InvalidTarget);
    expectRejected(battle, Play{kHero, kMixed, EnemyId{8}}, Error::InvalidTarget);
    expectRejected(battle, AdvanceEnemy{}, Error::WrongPhase);
    expectRejected(battle, RetryResolution{}, Error::WrongPhase);
    expectRejected(battle, UndoEnd{kHero}, Error::NotAvailable);
}

TEST(BattleTransaction, RollsBackDrawAndTeamEnergyOnOverflow)
{
    auto setup = opening();
    setup.cards[0].steps = {Draw{2}, GainEnergy{1, true}};
    Character partner{CharacterId{2}};
    partner.energy = std::numeric_limits<int>::max();
    setup.characters.push_back(partner);
    Battle battle = std::get<Battle>(Battle::create(setup));
    expectRejected(battle, Play{kHero, kMixed}, Error::Overflow);
}

// 最后一名角色登记后立即结算。第一击已计算但第二击超预算，不得发布任何单击。
TEST(BattleTransaction, RetryStartsAtAttackAndDoesNotRepeatImmediateSteps)
{
    auto setup = opening();
    setup.budget = 2;
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(kPlay);
    ASSERT_EQ(update.error, Error::BudgetExceeded);
    ASSERT_TRUE(update.accepted);
    const BattleState& locked = battle.state();
    ASSERT_EQ(locked.phase, Phase::Resolving);
    ASSERT_EQ(locked.pending.size(), 1U);
    EXPECT_EQ(update.failedAction, locked.pending[0].id);
    EXPECT_EQ(locked.pending[0].results.size(), 1U);
    EXPECT_EQ(locked.enemies.front().body.health, 20);
    EXPECT_EQ(locked.characters[0].energy, 0);
    EXPECT_EQ(locked.characters[0].hand.size(), 2U);
    ASSERT_EQ(update.events.size(), 2U);
    ASSERT_TRUE(std::holds_alternative<Played>(update.events[0]));
    EXPECT_EQ(std::get<StepFinished>(update.events[1]).index, 0U);
    expectRejected(battle, kPlay, Error::WrongPhase);
    expectRejected(battle, RetryResolution{}, Error::BudgetExceeded);

    const Update retried = battle.submit(RetryResolution{3});
    ASSERT_EQ(retried.error, Error::None);
    EXPECT_TRUE(retried.accepted);
    ASSERT_EQ(retried.events.size(), 3U);
    EXPECT_EQ(std::get<StepFinished>(retried.events.back()).index, 1U);
    EXPECT_EQ(battle.state().enemies.front().body.health, 14);
    EXPECT_EQ(battle.state().characters.front().drawPile.size(), 1U);
    EXPECT_EQ(battle.state().phase, Phase::EnemyTurn);
    expectRejected(battle, RetryResolution{}, Error::WrongPhase);

    setup.budget = 3;
    Battle uninterrupted = std::get<Battle>(Battle::create(setup));
    Events combined = update.events;
    combined.insert(combined.end(), retried.events.begin(), retried.events.end());
    EXPECT_EQ(uninterrupted.submit(kPlay).events, combined);
    EXPECT_EQ(battle.state(), uninterrupted.state());
}

TEST(BattleTransaction, DiscardsAllEarlierAttacksWhenLaterActionFails)
{
    auto setup = opening();
    Character partner{CharacterId{2}};
    partner.hand = {{CardId{5}, kCombo}};
    setup.characters.push_back(partner);
    setup.budget = 5;
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_TRUE(battle.submit(kPlay).accepted);
    const Update update = battle.submit(Play{partner.id, CardId{5}, kEnemy});
    ASSERT_EQ(update.error, Error::BudgetExceeded);
    ASSERT_EQ(battle.state().pending.size(), 2U);
    EXPECT_EQ(update.failedAction, battle.state().pending[1].id);
    EXPECT_EQ(battle.state().enemies[0].body.health, 20);
    EXPECT_TRUE(battle.state().characters[0].discard.empty());
    EXPECT_EQ(battle.submit(RetryResolution{6}).error, Error::None);
    EXPECT_EQ(battle.state().enemies[0].body.health, 8);
    EXPECT_EQ(battle.state().characters[0].discard.size(), 1U);
    EXPECT_EQ(battle.state().characters[1].discard.size(), 1U);
}

TEST(BattleTransaction, OnePlayerFinishesAfterEnemyAndFreshDraw)
{
    auto setup = opening();
    setup.cards[0].steps = {Attack{10}};
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_TRUE(battle.submit(kPlay).accepted);
    ASSERT_EQ(battle.state().phase, Phase::EnemyTurn);
    ASSERT_TRUE(battle.submit(AdvanceEnemy{}).accepted);
    ASSERT_TRUE(battle.canAct(kHero));
    EXPECT_EQ(battle.state().characters[0].body.health, 19);
    EXPECT_EQ(battle.state().turn, 2U);
    ASSERT_TRUE(battle.submit(Play{kHero, CardId{2}, kEnemy}).accepted);
    EXPECT_EQ(battle.state().outcome, Outcome::Victory);
    EXPECT_EQ(battle.state().phase, Phase::Finished);
    expectRejected(battle, AdvanceEnemy{}, Error::WrongPhase);
    expectRejected(battle, EndTurn{kHero}, Error::WrongPhase);
}
TEST(BattleTransaction, EnemyRetryDoesNotDoubleApplyFirstHit)
{
    auto setup = opening();
    setup.budget = 1;
    setup.characters[0].energy = 0;
    setup.enemies.push_back(Enemy{EnemyId{9}});
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.state().phase, Phase::EnemyTurn);
    expectRejected(battle, AdvanceEnemy{}, Error::BudgetExceeded);
    const Update update = battle.submit(AdvanceEnemy{2});
    ASSERT_EQ(update.error, Error::None);
    EXPECT_EQ(battle.state().turn, 2U);
    EXPECT_EQ(battle.state().characters.front().body.health, 18);
    EXPECT_EQ(update.events.size(), 2U);
}

TEST(BattleTransaction, IdentifiesFailingStepAndReactionPathWithoutPublishingHits)
{
    auto setup = opening();
    setup.cards[0].steps = {Attack{1}, Attack{1}};
    setup.budget = 2;
    for (const int counter : {0, 1})
    {
        setup.enemies[0].body.counterDamage = counter;
        Battle battle = std::get<Battle>(Battle::create(setup));
        const Update update = battle.submit(kPlay);
        ASSERT_EQ(update.error, Error::BudgetExceeded);
        EXPECT_EQ(update.failedStep, counter ? 0U : 1U);
        const std::vector<UnitId> expected{kHero, kEnemy, kHero};
        EXPECT_EQ(update.failureChain, counter ? expected : std::vector<UnitId>{});
        ASSERT_EQ(update.events.size(), 1U);
        EXPECT_TRUE(std::holds_alternative<Played>(update.events.front()));
    }
}

TEST(BattleTransaction, RefusesContradictoryMixedCardProgress)
{
    auto setup = opening();
    setup.cards[0].steps.push_back(Attack{1});
    setup.budget = 1;
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(kPlay).error, Error::BudgetExceeded);
    const auto& original = battle.state();
    ASSERT_EQ(original.pending.size(), 1U);
    ASSERT_TRUE(original.pending.front().hasAppliedEffect);
    ASSERT_TRUE(std::holds_alternative<Battle>(Battle::restore(setup.cards, original)));

    auto invalid = original;
    invalid.pending.front().hasAppliedEffect = false;
    EXPECT_EQ(std::get<Error>(Battle::restore(setup.cards, invalid)), Error::InvalidSetup);
    invalid = original;
    invalid.pending.front().results.push_back(StepResult{});
    EXPECT_EQ(std::get<Error>(Battle::restore(setup.cards, invalid)), Error::InvalidSetup);
}

TEST(BattleTransaction, ReportsActualDrawAndEffectiveHealing)
{
    auto setup = opening();
    setup.cards[0].steps = {Draw{2}, Heal{5}, Attack{1}};
    setup.characters[0].body.health = 18;
    setup.characters[0].drawPile.resize(1);
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(kPlay);
    ASSERT_EQ(update.error, Error::None);
    ASSERT_GE(update.events.size(), 3U);
    const auto& draw = std::get<StepFinished>(update.events[1]);
    EXPECT_EQ(draw.result.drawnCards, std::vector<CardId>{CardId{2}});
    EXPECT_EQ(std::get<StepFinished>(update.events[2]).result.healthRestored, 2);
}

} // namespace
} // namespace milk::battle

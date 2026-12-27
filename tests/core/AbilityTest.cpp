#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <variant>
#include <vector>

namespace milk::battle
{
namespace
{
constexpr CharacterId kHero{2};
constexpr CharacterId kAlly{3};
constexpr EnemyId kFront{33};
constexpr EnemyId kRear{22};
constexpr DefinitionId kFirst{1};
constexpr DefinitionId kSecond{2};
constexpr CardId kItem{1};
constexpr CardId kOther{2};
constexpr Play kTarget{kHero, kItem, kFront};

BattleSetup duel(const Attack& attack)
{
    Character hero{kHero};
    hero.hand = {{kItem, kFirst}};
    return {{{kFirst, 1, {attack}}}, {hero}, {Enemy{kFront}, Enemy{kRear}}};
}

std::vector<Hit> hits(const Update& update)
{
    std::vector<Hit> result;
    for (const auto& event : update.events)
    {
        if (auto* hit = std::get_if<Hit>(&event))
        {
            result.push_back(*hit);
        }
    }
    return result;
}

TEST(Ability, UsesDeclaredGroupOrderThenLogicalSeats)
{
    auto setup = duel(Attack{2, 1, Target::AllEnemies});
    std::get<Attack>(setup.cards[0].steps[0]).order = {kRear};
    setup.enemies.push_back(Enemy{EnemyId{1}});
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto list = hits(battle.submit(Play{kHero, kItem}));
    ASSERT_EQ(list.size(), 3U);
    EXPECT_TRUE(list[0].newBeat);
    EXPECT_FALSE(list[1].newBeat);
    EXPECT_FALSE(list[2].newBeat);
    EXPECT_EQ(list[0].target, UnitId{kRear});
    EXPECT_EQ(list[1].target, UnitId{kFront});
    EXPECT_EQ(list[2].target, UnitId{EnemyId{1}});
}

TEST(Ability, IndividualAndCombinedBatchesChangeCounterTiming)
{
    for (auto mode : {BatchMode::PerTarget, BatchMode::PerWave, BatchMode::Combined})
    {
        auto setup = duel({2, 2, Target::AllEnemies, mode});
        setup.characters.push_back(Character{kAlly});
        setup.enemies[0].body.counterDamage = 20;
        auto battle = std::get<Battle>(Battle::create(setup));
        ASSERT_EQ(battle.submit(Play{kHero, kItem}).error, Error::None);
        EXPECT_EQ(battle.state().enemies[0].body.health, mode == BatchMode::Combined ? 16 : 18);
        EXPECT_EQ(battle.state().enemies[1].body.health,
                  mode == BatchMode::PerTarget ? 20 : (mode == BatchMode::Combined ? 16 : 18));
    }
}

TEST(Ability, RequiresDeclaredSourcePolicyAfterFirstWaveKillsCaster)
{
    for (auto policy : {SourcePolicy::RequireAlive, SourcePolicy::PersistAfterDeath})
    {
        auto setup = duel({2, 3, Target::Selected, BatchMode::PerWave, policy});
        setup.characters.push_back(Character{kAlly});
        setup.enemies[0].body.counterDamage = 20;
        setup.cards[0].steps.push_back(
            Attack{1, 1, Target::Selected, BatchMode::PerWave, SourcePolicy::RequireDead});
        auto battle = std::get<Battle>(Battle::create(setup));
        ASSERT_EQ(battle.submit(kTarget).error, Error::None);
        EXPECT_EQ(battle.state().enemies[0].body.health,
                  policy == SourcePolicy::RequireAlive ? 17 : 13);
    }
}

TEST(Ability, StagePrecedesPriorityThenEventAndDeclarationOrder)
{
    auto setup = duel({2, 1, Target::AllEnemies});
    setup.enemies[0].body.reactions = {{ReactionKind::Counter, 0, 1, 1},
                                       {ReactionKind::Counter, 0, 1, 2}};
    setup.enemies[1].body.reactions = {{ReactionKind::Counter, 8, 1, 3},
                                       {ReactionKind::Counter, -5, 1, 4, -1},
                                       {ReactionKind::Counter, 0, 1, 5}};
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto list = hits(battle.submit(Play{kHero, kItem}));
    ASSERT_EQ(list.size(), 7U);
    const std::vector<int> expected{4, 3, 1, 2, 5};
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_EQ(list[i + 2].healthLoss, expected[i]);
    }
}

TEST(Ability, ReservesChargesAtEnqueueAndRollsBackOnFailure)
{
    auto setup = duel({2, 3, Target::Selected, BatchMode::Combined});
    setup.budget = 4;
    setup.enemies[0].body.reactions = {{ReactionKind::Counter, 0, 1, 3}};
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto failed = battle.submit(kTarget);
    ASSERT_TRUE(failed.accepted);
    EXPECT_EQ(failed.error, Error::BudgetExceeded);
    EXPECT_EQ(battle.state().enemies[0].body.reactions.front().remaining, 1);
    EXPECT_EQ(battle.state().enemies[0].body.health, 20);
    EXPECT_TRUE(hits(failed).empty());
    const auto retry = battle.submit(RetryResolution{20});
    ASSERT_EQ(retry.error, Error::None);
    EXPECT_EQ(hits(retry).size(), 4U);
    EXPECT_EQ(battle.state().enemies[0].body.reactions.front().remaining, 0);
    EXPECT_EQ(battle.state().characters[0].body.health, 17);
}

TEST(Ability, DeathTriggerResolvesBeforeReviveAndIsSpentOnlyOnce)
{
    auto setup = duel({20, 2});
    setup.enemies[0].body.reviveHealth = 2;
    setup.enemies[0].body.reactions = {{ReactionKind::Death, 1, 1, 6}};
    auto battle = std::get<Battle>(Battle::create(setup));
    auto list = hits(battle.submit(kTarget));
    ASSERT_EQ(list.size(), 3U);
    EXPECT_EQ(list[1].healthLoss, 6);
    EXPECT_EQ(list[2].healthLoss, 2);
    EXPECT_EQ(battle.state().enemies[0].body.reactions.front().remaining, 0);
}

TEST(Ability, DelayedFunctionRestoresAtCursorAndConditionReadsOnlyDirectResults)
{
    auto setup = duel({2});
    setup.cards[0].steps = {Shield{1}, GainEnergy{2}, Attack{4}, Heal{5}, Shield{1}};
    setup.cards[0].rules = {{StepTiming::Immediate},
                            {StepTiming::Delayed},
                            {},
                            {StepTiming::Auto, Condition::Damaged, 2},
                            {StepTiming::Auto, Condition::Applied, 2}};
    setup.characters[0].body.health = 10;
    setup.enemies[0].body.shields = 1;
    setup.characters.push_back(Character{kAlly});
    setup.characters[1].hand = {{kOther, kFirst}};
    auto battle = std::get<Battle>(Battle::create(setup));
    ASSERT_TRUE(battle.submit(kTarget).accepted);
    ASSERT_EQ(battle.state().pending.size(), 1U);
    EXPECT_EQ(battle.state().pending[0].results.size(), 1U);
    EXPECT_EQ(battle.state().characters[0].body.shields, 1);
    EXPECT_EQ(battle.state().characters[0].energy, 0);
    auto restored = std::get<Battle>(Battle::restore(setup.cards, battle.state()));
    ASSERT_TRUE(restored.submit(EndTurn{kAlly}).accepted);
    EXPECT_EQ(restored.state().characters[0].body.shields, 2);
    EXPECT_EQ(restored.state().characters[0].energy, 2);
    EXPECT_EQ(restored.state().characters[0].body.health, 10);
    EXPECT_EQ(restored.state().enemies[0].body.shields, 0);
}

TEST(Ability, LostTargetCanRefundConsumeOrUseNextLivingSeat)
{
    for (auto policy : {TargetLoss::Refund, TargetLoss::Consume, TargetLoss::Retarget})
    {
        auto setup = duel({20});
        setup.cards.push_back({kSecond, 1, {Attack{5}}});
        setup.cards[1].targetLoss = policy;
        setup.characters.push_back(Character{kAlly});
        setup.characters[1].hand = {{kOther, kSecond}};
        auto battle = std::get<Battle>(Battle::create(setup));
        ASSERT_TRUE(battle.submit(Play{kAlly, kOther, kFront}).accepted);
        ASSERT_TRUE(battle.submit(kTarget).accepted);
        EXPECT_EQ(battle.state().characters[1].energy, policy == TargetLoss::Refund ? 1 : 0);
        EXPECT_EQ(battle.state().characters[1].hand.size(), policy == TargetLoss::Refund ? 1U : 0U);
        EXPECT_EQ(battle.state().enemies[1].body.health, policy == TargetLoss::Retarget ? 15 : 20);
    }
}

TEST(Ability, ZeroCostNonCardOptionsStayInHandAcrossTurnsAndUseTargetValidation)
{
    for (auto kind : {ActionKind::Potion, ActionKind::Relic, ActionKind::Skill})
    {
        auto setup = duel({2});
        setup.cards.push_back({kSecond, 0, {Attack{3}}});
        setup.cards[1].kind = kind;
        auto& owner = setup.characters[0];
        owner.hand.clear();
        owner.drawPile = {{kItem, kFirst}, {kOther, kSecond}};
        owner.handSize = 1;
        owner.energy = 0;
        owner.energyPerTurn = 0;
        auto battle = std::get<Battle>(Battle::create(setup));
        ASSERT_TRUE(battle.canAct(kHero));
        ASSERT_EQ(battle.state().characters[0].hand.size(), 2U);
        EXPECT_EQ(battle.submit(Play{kHero, kOther}).error, Error::InvalidTarget);
        ASSERT_TRUE(battle.submit(EndTurn{kHero}).accepted);
        ASSERT_TRUE(battle.submit(Expire{battle.state().window}).accepted);
        ASSERT_EQ(battle.state().characters[0].hand.size(), 1U);
        EXPECT_EQ(battle.state().characters[0].hand[0].id, kOther);
        ASSERT_TRUE(battle.submit(AdvanceEnemy{}).accepted);
        EXPECT_TRUE(battle.canAct(kHero));
        ASSERT_TRUE(battle.submit(Play{kHero, kOther, kFront}).accepted);
        EXPECT_EQ(battle.state().characters[0].exhausted.size(), 1U);
        EXPECT_EQ(battle.state().phase, Phase::EnemyTurn);
        EXPECT_EQ(battle.state().enemies[0].body.health, 17);
    }
}

TEST(Ability, RejectsInvalidPoliciesAndCorruptReactionCounters)
{
    auto setup = duel({2});
    setup.cards[0].rules = {{StepTiming::Immediate}};
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidDefinition);
    setup.cards[0].rules = {{StepTiming::Auto, Condition::Killed, 0}};
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidDefinition);
    setup.cards[0].rules.clear();
    auto battle = std::get<Battle>(Battle::create(setup));
    BattleState invalid = battle.state();
    invalid.enemies[0].body.reactions = {{ReactionKind::Death, 0, -1, 2}};
    EXPECT_EQ(std::get<Error>(Battle::restore(setup.cards, invalid)), Error::InvalidSetup);
}

TEST(Ability, RandomTargetAdvancesOncePerBatchWithoutAffectingDeckStream)
{
    for (auto mode : {BatchMode::PerWave, BatchMode::PerTarget, BatchMode::Combined})
    {
        auto setup = duel({1, 4, Target::RandomEnemy, mode});
        setup.targetState = 123;
        setup.characters[0].shuffleState = 73;
        auto battle = std::get<Battle>(Battle::create(setup));
        EXPECT_EQ(battle.submit(kTarget).error, Error::InvalidTarget);
        EXPECT_EQ(battle.state().targetState, 123U);
        const auto list = hits(battle.submit(Play{kHero, kItem}));
        ASSERT_EQ(list.size(), 4U);
        auto seed = setup.targetState;
        EnemyId expected{};
        for (std::size_t i = 0; i < list.size(); ++i)
        {
            if (!i || mode != BatchMode::Combined)
            {
                expected = setup.enemies[random::index(2, seed)].id;
            }
            EXPECT_EQ(list[i].target, UnitId{expected});
        }
        EXPECT_EQ(battle.state().targetState, seed);
        EXPECT_EQ(battle.state().characters[0].shuffleState, 73U);
    }
}

TEST(Ability, RandomAttackRestoresCandidateCursorOnFailureAndExcludesDeadTargets)
{
    auto setup = duel({20, 3, Target::RandomEnemy});
    setup.targetState = 76;
    setup.budget = 2;
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto failed = battle.submit(Play{kHero, kItem});
    ASSERT_EQ(failed.error, Error::BudgetExceeded);
    EXPECT_TRUE(hits(failed).empty());
    EXPECT_EQ(battle.state().targetState, setup.targetState);
    auto restored = std::get<Battle>(Battle::restore(setup.cards, battle.state()));
    const auto resolved = battle.submit(RetryResolution{5});
    ASSERT_EQ(resolved.error, Error::None);
    const auto list = hits(resolved);
    ASSERT_EQ(list.size(), 2U);
    EXPECT_NE(list[0].target, list[1].target);
    EXPECT_EQ(restored.submit(RetryResolution{5}).events, resolved.events);
    EXPECT_EQ(restored.state(), battle.state());
    EXPECT_EQ(battle.state().outcome, Outcome::Victory);
}

std::vector<ReactionApplied> support(const Update& update)
{
    std::vector<ReactionApplied> result;
    for (const auto& event : update.events)
    {
        if (const auto* effect = std::get_if<ReactionApplied>(&event))
        {
            result.push_back(*effect);
        }
    }
    return result;
}

TEST(Ability, DamageConditionSpendsOnlyOnPositiveLossAndAffectsTheNextWave)
{
    auto setup = duel({4, 3});
    auto& enemy = setup.enemies.front().body;
    enemy.shields = 1;
    enemy.reactions = {
        {ReactionKind::Counter, 1, 2, 1, 0, Condition::Damaged, ReactionEffect::Heal},
        {ReactionKind::Counter, 0, 2, 1, 0, Condition::Damaged, ReactionEffect::Shield}};
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto update = battle.submit(kTarget);
    ASSERT_EQ(update.error, Error::None);
    const auto list = hits(update);
    ASSERT_EQ(list.size(), 3U);
    EXPECT_TRUE(list[0].shieldSpent);
    EXPECT_EQ(list[1].healthLoss, 4);
    EXPECT_TRUE(list[2].shieldSpent);
    const auto& body = battle.state().enemies.front().body;
    EXPECT_EQ(body.health, 17);
    EXPECT_EQ(body.shields, 0);
    for (const auto& rule : body.reactions)
    {
        EXPECT_EQ(rule.remaining, 1);
    }
    const std::vector<ReactionApplied> expected{{kFront, kFront, ReactionEffect::Heal, 1},
                                                {kFront, kFront, ReactionEffect::Shield, 1}};
    EXPECT_EQ(support(update), expected);
}

TEST(Ability, TestsPostHitConditionsBeforeEnqueuingAndCapsRecovery)
{
    auto setup = duel({2, 2});
    auto& enemy = setup.enemies.front().body;
    enemy.shields = 1;
    enemy.reactions = {
        {ReactionKind::Counter, 1, 1, 5, 0, Condition::Wounded, ReactionEffect::Heal},
        {ReactionKind::Counter, 0, 1, 2, 0, Condition::Shielded, ReactionEffect::Damage}};
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto update = battle.submit(kTarget);
    ASSERT_EQ(update.error, Error::None);
    const auto effects = support(update);
    ASSERT_EQ(effects.size(), 1U);
    EXPECT_EQ(effects[0].amount, 2);
    EXPECT_EQ(battle.state().enemies[0].body.health, 20);
    EXPECT_EQ(battle.state().enemies[0].body.reactions[1].remaining, 1);
    EXPECT_EQ(battle.state().characters[0].body.health, 20);
}

TEST(Ability, DeathSummonCancelsEliminationAfterTheLastEnemyDies)
{
    for (int damage : {0, 20})
    {
        auto setup = duel({20, 1, Target::AllEnemies});
        setup.enemies[0].body.deathDamage = damage;
        setup.enemies[1].body.reactions = {
            {ReactionKind::Death, 0, 1, 6, 0, Condition::Damaged, ReactionEffect::Summon}};
        auto battle = std::get<Battle>(Battle::create(setup));
        const auto update = battle.submit(Play{kHero, kItem});
        ASSERT_EQ(update.error, Error::None);
        const auto effects = support(update);
        ASSERT_EQ(effects.size(), 1U);
        EXPECT_EQ(effects[0], (ReactionApplied{kRear, kFront, ReactionEffect::Summon, 6}));
        EXPECT_EQ(battle.state().outcome, damage ? Outcome::Defeat : Outcome::Ongoing);
        EXPECT_EQ(battle.state().enemies[0].id, kFront);
        EXPECT_EQ(battle.state().enemies[0].body.health, 6);
        EXPECT_EQ(battle.state().enemies[1].body.health, 0);
        EXPECT_EQ(battle.state().enemies[1].body.reactions[0].remaining, 0);
        EXPECT_EQ(hits(update).size(), damage ? 3U : 2U);
        auto reloaded = std::get<Battle>(Battle::restore(setup.cards, battle.state()));
        EXPECT_EQ(reloaded.state(), battle.state());
    }
}

TEST(Ability, SummonPreservesAlliedSlotAndCardIdentityOnEnemyTurn)
{
    auto setup = duel({2});
    setup.characters.push_back(Character{kAlly});
    setup.characters[1].body.reactions = {
        {ReactionKind::Death, 0, 1, 50, 0, Condition::Always, ReactionEffect::Summon}};
    for (auto& enemy : setup.enemies)
    {
        enemy.attack = 20;
    }
    auto battle = std::get<Battle>(Battle::create(setup));
    ASSERT_TRUE(battle.submit(EndTurn{kHero}).accepted);
    ASSERT_TRUE(battle.submit(Expire{battle.state().window}).accepted);
    auto update = battle.submit(AdvanceEnemy{});
    ASSERT_EQ(update.error, Error::None);
    const auto effects = support(update);
    ASSERT_EQ(effects.size(), 1U);
    EXPECT_EQ(effects.front(), (ReactionApplied{kAlly, kHero, ReactionEffect::Summon, 20}));
    EXPECT_EQ(battle.state().outcome, Outcome::Ongoing);
    ASSERT_TRUE(battle.canAct(kHero));
    EXPECT_EQ(battle.state().characters.front().hand.front().id, kItem);
    EXPECT_EQ(battle.state().characters[1].body.health, 0);
}

TEST(Ability, SummonDoesNotReplaceAnOccupiedSlotOrItsOwner)
{
    auto setup = duel({20});
    setup.enemies[0].body.reactions = {
        {ReactionKind::Death, 0, 1, 3, 0, Condition::Always, ReactionEffect::Summon}};
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto update = battle.submit(kTarget);
    ASSERT_EQ(update.error, Error::None);
    EXPECT_TRUE(support(update).empty());
    EXPECT_EQ(battle.state().enemies[0].body.health, 0);
    EXPECT_EQ(battle.state().enemies[0].body.reactions[0].remaining, 0);
    EXPECT_EQ(battle.state().enemies[1].body.health, 20);
}

TEST(Ability, DeathSummonCanBeKilledAgainInTheFollowingWave)
{
    auto setup = duel({20, 2, Target::AllEnemies});
    setup.enemies[1].body.reactions = {
        {ReactionKind::Death, 0, 1, 3, 0, Condition::Always, ReactionEffect::Summon}};
    auto battle = std::get<Battle>(Battle::create(setup));
    const auto update = battle.submit(Play{kHero, kItem});
    ASSERT_EQ(update.error, Error::None);
    const auto list = hits(update);
    ASSERT_EQ(list.size(), 3U);
    EXPECT_EQ(list.back().target, UnitId{kFront});
    EXPECT_EQ(list.back().healthLoss, 3);
    EXPECT_EQ(battle.state().outcome, Outcome::Victory);
}

TEST(Ability, ReactionWorkSharesTransactionBudgetAndChecksShieldOverflow)
{
    auto setup = duel({2});
    auto& body = setup.enemies[0].body;
    body.reactions = {
        {ReactionKind::Counter, 0, 1, 2, 0, Condition::Always, ReactionEffect::Shield}};
    setup.budget = 2;
    auto battle = std::get<Battle>(Battle::create(setup));
    auto update = battle.submit(kTarget);
    EXPECT_EQ(update.error, Error::BudgetExceeded);
    EXPECT_EQ(battle.state().enemies[0].body, body);
    EXPECT_TRUE(support(update).empty());
    ASSERT_EQ(battle.submit(RetryResolution{3}).error, Error::None);
    EXPECT_EQ(battle.state().enemies[0].body.shields, 2);

    setup.budget = 3;
    body.shields = std::numeric_limits<int>::max();
    auto overflow = std::get<Battle>(Battle::create(setup));
    EXPECT_EQ(overflow.submit(kTarget).error, Error::Overflow);
    EXPECT_EQ(overflow.state().enemies[0].body, body);
}

TEST(Ability, RejectsInvalidReactionCombinationsOnCreationAndRestore)
{
    auto setup = duel({1});
    auto battle = std::get<Battle>(Battle::create(setup));
    for (const auto& rule : std::vector<ReactionRule>{
             {ReactionKind::Death, 0, 1, 2, 0, Condition::Always, ReactionEffect::Heal},
             {ReactionKind::Death, 0, 1, 2, 0, Condition::Always, ReactionEffect::Shield},
             {ReactionKind::Counter, 0, 1, 2, 0, Condition::Drawn, ReactionEffect::Summon},
             {ReactionKind::Counter,
              0,
              1,
              2,
              0,
              Condition::Always,
              static_cast<ReactionEffect>(99)}})
    {
        setup.enemies.front().body.reactions = {rule};
        EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
        auto state = battle.state();
        state.enemies.front().body.reactions = {rule};
        EXPECT_EQ(std::get<Error>(Battle::restore(setup.cards, state)), Error::InvalidSetup);
    }
}
} // namespace
} // namespace milk::battle

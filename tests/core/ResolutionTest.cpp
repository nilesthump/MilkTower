#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <variant>
#include <vector>

namespace milk::battle
{
namespace
{
constexpr CharacterId kHero{4};
constexpr CardId kCard{8};
constexpr DefinitionId kAttack{1};
constexpr EnemyId kFirst{12};
constexpr EnemyId kSecond{3};

BattleSetup duel(Attack attack)
{
    Character hero{kHero};
    hero.hand = {{kCard, kAttack}};
    return {{{kAttack, 1, {attack}}}, {hero}, {Enemy{kFirst}}};
}

template <typename T>
std::vector<T> collect(const Update& update)
{
    std::vector<T> matches;
    for (const Event& event : update.events)
    {
        if (const auto* match = std::get_if<T>(&event))
        {
            matches.push_back(*match);
        }
    }
    return matches;
}

// HIT-01 至 HIT-04。全额护盾抵消的是整段命中，不能据此退卡或退费。
void checkHits(Attack attack, Fighter body, const std::vector<int>& losses, int total)
{
    auto setup = duel(attack);
    setup.enemies.front().body = body;
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(Play{kHero, kCard, kFirst});
    ASSERT_EQ(update.error, Error::None);
    const auto hits = collect<Hit>(update);
    ASSERT_EQ(hits.size(), losses.size());
    for (std::size_t index = 0; index < losses.size(); ++index)
    {
        EXPECT_EQ(hits[index].healthLoss, losses[index]);
        EXPECT_EQ(hits[index].shieldSpent, index == 0 && body.shields == 1);
    }
    const auto steps = collect<StepFinished>(update);
    ASSERT_EQ(steps.size(), 1U);
    EXPECT_EQ(steps[0].result.status, StepStatus::Applied);
    EXPECT_EQ(steps[0].result.healthLoss, total);
    EXPECT_EQ(battle.state().enemies.front().body.health, body.health - total);
    EXPECT_EQ(battle.state().enemies.front().body.shields, 0);
    EXPECT_TRUE(battle.state().characters.front().hand.empty());
    EXPECT_EQ(battle.state().characters.front().energy, 0);
    EXPECT_TRUE(collect<Refunded>(update).empty());
}

TEST(Resolution, DefenseAppliesToEveryHit)
{
    checkHits(Attack{2, 5}, Fighter{.defense = 1}, {1, 1, 1, 1, 1}, 5);
    checkHits(Attack{10}, Fighter{.defense = 1}, {9}, 9);
}

TEST(Resolution, ShieldStopsOneHitAndCountsAsApplied)
{
    checkHits(Attack{2, 5}, Fighter{.shields = 1}, {0, 2, 2, 2, 2}, 8);
    checkHits(Attack{10}, Fighter{.shields = 1}, {0}, 0);
}

TEST(Resolution, DefenseThenShieldThenBlock)
{
    auto setup = duel(Attack{2});
    setup.cards.front().steps.push_back(Attack{10, 3});
    setup.enemies.front().body = Fighter{.defense = 2, .block = 9, .shields = 1};
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(Play{kHero, kCard, kFirst});
    ASSERT_EQ(update.error, Error::None);
    const std::vector<Hit> expected = {{kHero, kFirst, 0, 0, false},
                                       {kHero, kFirst, 0, 0, true},
                                       {kHero, kFirst, 0, 8, false},
                                       {kHero, kFirst, 7, 1, false}};
    EXPECT_EQ(collect<Hit>(update), expected);
    const Fighter& enemy = battle.state().enemies.front().body;
    EXPECT_EQ(enemy.health, 13);
    EXPECT_EQ(enemy.defense, 2);
    EXPECT_EQ(enemy.block, 0);
    EXPECT_EQ(enemy.shields, 0);
}

// BATCH-01 战位故意与 ID 逆序。场上另有角色仍活着，后续波次只因来源死亡停下。
TEST(Resolution, AreaHitsFinishBeforeCounterAndNextWaveRequiresLivingSource)
{
    auto setup = duel(Attack{3, 2, Target::AllEnemies});
    setup.characters.push_back(Character{CharacterId{2}});
    setup.enemies.front().body.counterDamage = 20;
    setup.enemies.push_back(Enemy{kSecond});
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(Play{kHero, kCard});
    ASSERT_EQ(update.error, Error::None);
    const std::vector<Hit> expected = {{kHero, kFirst, 3, 0, false},
                                       {kHero, kSecond, 3, 0, false, false},
                                       {kFirst, kHero, 20, 0, false}};
    EXPECT_EQ(collect<Hit>(update), expected);
    EXPECT_EQ(battle.state().outcome, Outcome::Ongoing);
    EXPECT_EQ(battle.state().enemies[1].body.health, 17);
    EXPECT_TRUE(collect<Refunded>(update).empty());
}

TEST(Resolution, ChildReactionsFinishBeforeSiblingAndKeepOwnDamageAttribution)
{
    auto setup = duel(Attack{2, 1, Target::AllEnemies});
    setup.characters.front().body.counterDamage = 5;
    const Fighter defender{.health = 5, .counterDamage = 1};
    setup.enemies = {{kFirst, defender}, {kSecond, defender}};
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(Play{kHero, kCard});
    ASSERT_EQ(update.error, Error::None);
    const std::vector<Hit> expected = {{kHero, kFirst, 2, 0, false},
                                       {kHero, kSecond, 2, 0, false, false},
                                       {kFirst, kHero, 1, 0, false},
                                       {kHero, kFirst, 3, 0, false},
                                       {kSecond, kHero, 1, 0, false},
                                       {kHero, kSecond, 3, 0, false}};
    EXPECT_EQ(collect<Hit>(update), expected);
    const auto steps = collect<StepFinished>(update);
    ASSERT_EQ(steps.size(), 1U);
    EXPECT_EQ(steps.front().result.healthLoss, 4);
    EXPECT_EQ(steps.front().result.kills, 0);
    EXPECT_EQ(battle.state().outcome, Outcome::Victory);
}

// DEATH-01 先全灭的一方负。亡语后复活撤销原来的全灭标记。
TEST(Resolution, DeathOrderIsEvaluatedAfterRevival)
{
    for (int reviveHealth : {0, 3})
    {
        SCOPED_TRACE(reviveHealth);
        auto setup = duel(Attack{30});
        setup.enemies.front().body = Fighter{.deathDamage = 20, .reviveHealth = reviveHealth};
        Battle battle = std::get<Battle>(Battle::create(setup));
        const Update update = battle.submit(Play{kHero, kCard, kFirst});
        ASSERT_EQ(update.error, Error::None);
        const std::vector<Died> deaths = {{kFirst}, {kHero}};
        EXPECT_EQ(collect<Died>(update), deaths);
        EXPECT_EQ(battle.state().phase, Phase::Finished);
        EXPECT_EQ(battle.state().outcome, reviveHealth ? Outcome::Defeat : Outcome::Victory);
        EXPECT_EQ(battle.state().enemies.front().body.health, reviveHealth);
        EXPECT_EQ(battle.state().enemies.front().body.reviveHealth, 0);
    }
}

TEST(Resolution, EachWaveChecksForRevivedAndRemovedTargets)
{
    auto setup = duel(Attack{10, 3, Target::AllEnemies});
    setup.enemies = {{kFirst, Fighter{.health = 1, .reviveHealth = 4}},
                     {kSecond, Fighter{.health = 2}}};
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(Play{kHero, kCard});
    ASSERT_EQ(update.error, Error::None);
    const std::vector<Hit> expected = {{kHero, kFirst, 1, 0, false},
                                       {kHero, kSecond, 2, 0, false, false},
                                       {kHero, kFirst, 4, 0, false}};
    EXPECT_EQ(collect<Hit>(update), expected);
    EXPECT_EQ(collect<Revived>(update), std::vector<Revived>{{kFirst}});
    EXPECT_EQ(battle.state().outcome, Outcome::Victory);
}

TEST(Resolution, EnemyAttackUsesTheSameDeathOrder)
{
    auto setup = duel(Attack{1});
    setup.characters.front().body.deathDamage = 20;
    setup.enemies.front().attack = 20;
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(Play{kHero, kCard, kFirst}).error, Error::None);
    ASSERT_EQ(battle.state().phase, Phase::EnemyTurn);
    const Update update = battle.submit(AdvanceEnemy{});
    ASSERT_EQ(update.error, Error::None);
    const std::vector<Died> deaths = {{kHero}, {kFirst}};
    EXPECT_EQ(collect<Died>(update), deaths);
    EXPECT_EQ(battle.state().outcome, Outcome::Defeat);
}

TEST(Resolution, UnboundedCountersAbortWithoutPublishingHits)
{
    auto setup = duel(Attack{2});
    setup.characters.front().body = Fighter{.defense = 1, .counterDamage = 1};
    setup.enemies.front().body = Fighter{.defense = 1, .counterDamage = 1};
    Battle battle = std::get<Battle>(Battle::create(setup));
    const Update update = battle.submit(Play{kHero, kCard, kFirst});
    EXPECT_EQ(update.error, Error::BudgetExceeded);
    EXPECT_TRUE(update.accepted);
    EXPECT_TRUE(collect<Hit>(update).empty());
    EXPECT_EQ(battle.state().phase, Phase::Resolving);
    EXPECT_EQ(battle.state().enemies.front().body.health, 20);
    EXPECT_EQ(battle.state().pending.size(), 1U);
}
} // namespace
} // namespace milk::battle

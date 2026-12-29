#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <variant>

namespace milk::battle
{
namespace
{
constexpr CharacterId kHero{1};
constexpr EnemyId kMoth{55};
constexpr EnemyId kLantern{77};

TEST(Monster, FlyingDoesNotDependOnSlotAndHeavyAttackSurvivesRestore)
{
    const Enemy moth{kMoth, {14, 14}, 4, Species::Moth};
    const Enemy lantern{kLantern, {20, 20}, 3, Species::Lantern};
    for (const bool reverse : {false, true})
    {
        auto setup = BattleSetup{{}, {{kHero, {}, 0, 0}}, {moth, lantern}};
        if (reverse)
        {
            setup.enemies = {lantern, moth};
        }
        auto fight = std::get<Battle>(Battle::create(setup));
        const auto index = reverse ? 1U : 0U;
        EXPECT_TRUE(isFlying(fight.state().enemies[index].species));
        EXPECT_FALSE(isFlying(fight.state().enemies[1 - index].species));
        EXPECT_EQ(intent(fight.state(), moth).move, EnemyMove::Charge);
        EXPECT_EQ(intent(fight.state(), lantern).ally, kMoth);
        auto update = fight.submit(AdvanceEnemy{});
        ASSERT_TRUE(update.accepted);
        EXPECT_EQ(fight.state().characters.front().body.health, 20);
        EXPECT_EQ(fight.state().enemies[index].body.shields, 1);
        ASSERT_EQ(update.events.size(), 1U);
        EXPECT_EQ(std::get<ReactionApplied>(update.events.front()).target, UnitId{kMoth});

        auto copy = std::get<Battle>(Battle::restore({}, fight.state()));
        EXPECT_EQ(intent(copy.state(), moth).move, EnemyMove::Heavy);
        EXPECT_EQ(intent(copy.state(), moth).amount, 8);
        EXPECT_EQ(intent(copy.state(), lantern).move, EnemyMove::Attack);
        ASSERT_TRUE(copy.submit(AdvanceEnemy{}).accepted);
        ASSERT_TRUE(fight.submit(AdvanceEnemy{}).accepted);
        EXPECT_EQ(fight.state(), copy.state());
        EXPECT_EQ(copy.state().characters.front().body.health, 9);
    }
}

TEST(Monster, LoneSupportAttacksAndInvalidGrowthIsRejected)
{
    BattleSetup setup{{}, {{kHero, {}, 0, 0}}, {{kLantern, {25, 25}, 3, Species::Lantern}}};
    auto fight = std::get<Battle>(Battle::create(setup));
    EXPECT_EQ(intent(fight.state(), fight.state().enemies[0]).move, EnemyMove::Attack);
    ASSERT_TRUE(fight.submit(AdvanceEnemy{}).accepted);
    EXPECT_EQ(fight.state().characters.front().body.health, 17);
    auto& enemy = setup.enemies[0];
    enemy.species = Species::Moth;
    enemy.attack = std::numeric_limits<int>::max();
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
    enemy.attack = 5;
    enemy.rainShield = true;
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
}

TEST(Monster, WeaponAddsDamageToFirstWaveOnlyAndDoesNotBoostAbilities)
{
    for (const auto kind : {ActionKind::Card, ActionKind::Relic})
    {
        Character actor{kHero};
        actor.attackBonus = 3;
        actor.hand = {{CardId{1}, DefinitionId{8}}};
        CardDefinition card{
            DefinitionId{8},
            1,
            {Shield{1}, Attack{2, 3, Target::AllEnemies}, Attack{3, 1, Target::AllEnemies}}};
        card.kind = kind;
        BattleSetup setup{{card}, {actor}, {{kMoth, {20, 20}}, {kLantern, {20, 20}}}};
        auto fight = std::get<Battle>(Battle::create(setup));
        ASSERT_TRUE(fight.submit(Play{kHero, CardId{1}}).accepted);
        for (const auto& enemy : fight.state().enemies)
        {
            EXPECT_EQ(enemy.body.health, kind == ActionKind::Card ? 8 : 11);
        }
    }
}
} // namespace
} // namespace milk::battle

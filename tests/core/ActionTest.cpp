#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <variant>
#include <vector>

namespace milk::battle
{
namespace
{
constexpr CharacterId kLeader{91};
constexpr CharacterId kPartner{7};
constexpr EnemyId kTarget{5};
constexpr EnemyId kReserve{2};
constexpr DefinitionId kStrike{1};
constexpr DefinitionId kCombo{2};
constexpr BattleCard kOpening{CardId{11}, kStrike};
constexpr BattleCard kFollowUp{CardId{12}, kStrike};
constexpr BattleCard kMixed{CardId{13}, kCombo};

BattleSetup raceForTarget()
{
    // 角色与敌人的身份都故意和战位逆序。第二只敌人保证攻击后仍能继续操作。
    Character leader{kLeader};
    leader.hand = {kOpening};
    Character partner{kPartner};
    partner.hand = {kFollowUp};
    Enemy target{kTarget};
    target.body.health = 4;
    return {{{kStrike, 1, {Attack{10}}}}, {leader, partner}, {target, Enemy{kReserve}}};
}

std::vector<StepStatus> stepsFor(const Events& events, ActionId action)
{
    std::vector<StepStatus> statuses;
    for (const Event& event : events)
    {
        const auto* step = std::get_if<StepFinished>(&event);
        if (step && step->action == action)
        {
            statuses.push_back(step->result.status);
        }
    }
    return statuses;
}

// CARD-01 同优先级时只按战位决定谁击杀，后手拿回同一张实例和对应费用。
TEST(CardAction, RefundsTheSameCardRegardlessOfArrivalOrder)
{
    const Play opening{kLeader, kOpening.id, kTarget};
    const Play followUp{kPartner, kFollowUp.id, kTarget};
    for (bool isReversed : {false, true})
    {
        SCOPED_TRACE(isReversed);
        Battle battle = std::get<Battle>(Battle::create(raceForTarget()));
        ASSERT_EQ(battle.submit(isReversed ? followUp : opening).error, Error::None);
        EXPECT_EQ(battle.state().enemies[0].body.health, 4);
        const Update update = battle.submit(isReversed ? opening : followUp);
        ASSERT_EQ(update.error, Error::None);
        EXPECT_EQ(battle.state().enemies[0].body.health, 0);
        EXPECT_EQ(battle.state().characters[0].discard, std::vector<BattleCard>{kOpening});
        const Character& partner = battle.state().characters[1];
        EXPECT_EQ(partner.hand, std::vector<BattleCard>{kFollowUp});
        EXPECT_TRUE(partner.discard.empty());
        EXPECT_EQ(partner.energy, 1);
        EXPECT_EQ(std::count_if(update.events.begin(),
                                update.events.end(),
                                [](const Event& event)
                                {
                                    const auto* refund = std::get_if<Refunded>(&event);
                                    return refund && refund->card == kFollowUp.id;
                                }),
                  1);
        EXPECT_TRUE(battle.canAct(kPartner));
        EXPECT_EQ(battle.submit(Play{kPartner, kFollowUp.id, kReserve}).error, Error::None);
        EXPECT_EQ(battle.state().enemies[1].body.health, 10);
    }
}

TEST(CardAction, PriorityOutranksFirstSeatAtIntegerExtremes)
{
    auto setup = raceForTarget();
    setup.cards.front().priority = std::numeric_limits<int>::min();
    setup.cards.push_back({kCombo, 1, {Attack{10}}, std::numeric_limits<int>::max()});
    setup.characters[1].hand = {kMixed};
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(Play{kLeader, kOpening.id, kTarget}).error, Error::None);
    ASSERT_EQ(battle.submit(Play{kPartner, kMixed.id, kTarget}).error, Error::None);
    EXPECT_EQ(battle.state().enemies[0].body.health, 0);
    EXPECT_EQ(battle.state().characters[0].hand, std::vector<BattleCard>{kOpening});
    EXPECT_EQ(battle.state().characters[0].energy, 1);
    EXPECT_EQ(battle.state().characters[1].discard, std::vector<BattleCard>{kMixed});
    EXPECT_EQ(battle.state().characters[1].energy, 0);
}

// CARD-02 从已登记的内存快照继续，失效攻击仍可执行不依赖命中的尾段。
TEST(CardAction, ResumesAfterDrawWithoutReplayingOrRefunding)
{
    auto setup = raceForTarget();
    setup.cards.push_back({kCombo, 1, {Draw{2}, Attack{10}, Heal{3}, Drain{1}, KillReward{1, 2}}});
    Character& partner = setup.characters[1];
    partner.body.health = 8;
    partner.hand = {kMixed};
    partner.drawPile = {kFollowUp, {CardId{14}, kStrike}, {CardId{15}, kStrike}};

    Battle original = std::get<Battle>(Battle::create(setup));
    const Update registered = original.submit(Play{kPartner, kMixed.id, kTarget});
    ASSERT_EQ(registered.error, Error::None);
    const BattleState saved = original.state();
    ASSERT_EQ(saved.pending.size(), 1U);
    const PendingAction& action = saved.pending.front();
    EXPECT_EQ(action.card, kMixed);
    EXPECT_EQ(action.reservedCost, 1);
    EXPECT_TRUE(action.hasAppliedEffect);
    EXPECT_EQ(action.results.size(), 1U);
    EXPECT_EQ(saved.characters[1].energy, 0);
    EXPECT_EQ(saved.characters[1].body.health, 8);
    EXPECT_EQ(saved.characters[1].hand.size(), 2U);
    EXPECT_EQ(saved.characters[1].drawPile.size(), 1U);
    EXPECT_FALSE(original.canAct(kPartner));

    Battle restored = original;
    const Play finish{kLeader, kOpening.id, kTarget};
    const Update settled = restored.submit(finish);
    ASSERT_EQ(settled.error, Error::None);
    EXPECT_EQ(original.state(), saved);
    EXPECT_EQ(stepsFor(settled.events, action.id),
              (std::vector{StepStatus::TargetLost,
                           StepStatus::Applied,
                           StepStatus::ConditionFailed,
                           StepStatus::ConditionFailed}));
    const Character& after = restored.state().characters[1];
    EXPECT_EQ(after.body.health, 11);
    EXPECT_EQ(after.energy, 0);
    EXPECT_EQ(after.hand, saved.characters[1].hand);
    EXPECT_EQ(after.drawPile, saved.characters[1].drawPile);
    EXPECT_EQ(after.discard, std::vector<BattleCard>{kMixed});
    EXPECT_TRUE(restored.state().pending.empty());
    EXPECT_EQ(original.submit(finish).events, settled.events);
    EXPECT_EQ(original.state(), restored.state());
}

TEST(CardAction, ConsumesCardEvenWhenShieldAbsorbsAllDamage)
{
    auto setup = raceForTarget();
    setup.characters.resize(1);
    setup.characters[0].body.health = 8;
    setup.cards.front().steps = {Attack{10}, Drain{0}, KillReward{0, 2}};
    setup.enemies.front().body.shields = 1;
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(Play{kLeader, kOpening.id, kTarget}).error, Error::None);
    const Character& leader = battle.state().characters[0];
    EXPECT_EQ(leader.body.health, 8);
    EXPECT_EQ(leader.energy, 0);
    EXPECT_TRUE(leader.hand.empty());
    EXPECT_EQ(leader.discard, std::vector<BattleCard>{kOpening});
    EXPECT_EQ(battle.state().enemies[0].body.shields, 0);
    EXPECT_EQ(battle.state().enemies[0].body.health, 4);
}

TEST(CardAction, DrainsOnlyLostHealthAndRewardsOneDirectKill)
{
    auto setup = raceForTarget();
    setup.characters.resize(1);
    setup.characters[0].body.health = 8;
    setup.cards.front().steps = {Attack{10, 5}, Drain{0}, KillReward{0, 2}};
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_EQ(battle.submit(Play{kLeader, kOpening.id, kTarget}).error, Error::None);
    const Character& leader = battle.state().characters[0];
    EXPECT_EQ(leader.body.health, 12);
    EXPECT_EQ(leader.energy, 2);
    EXPECT_EQ(leader.discard, std::vector<BattleCard>{kOpening});
    EXPECT_EQ(battle.state().enemies[1].body.health, 20);
}
} // namespace
} // namespace milk::battle

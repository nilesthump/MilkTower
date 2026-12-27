#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <variant>
#include <vector>

namespace milk::battle
{
namespace
{
constexpr CharacterId kHero{8};
constexpr DefinitionId kShield{2};
constexpr DefinitionId kDraw{3};
constexpr EnemyId kEnemy{6};

BattleSetup cards()
{
    Character hero{kHero};
    hero.handSize = 3;
    hero.shuffleState = 0;
    for (std::uint32_t id = 1; id <= 5; ++id)
    {
        hero.drawPile.push_back({CardId{id}, id == 2 ? kDraw : kShield});
    }
    return {{{kShield, 0, {Shield{1}}}, {kDraw, 0, {Draw{99}}, 0, true}}, {hero}, {Enemy{kEnemy}}};
}

std::vector<CardId> ids(const std::vector<BattleCard>& zone)
{
    std::vector<CardId> result;
    for (const auto& card : zone)
    {
        result.push_back(card.id);
    }
    return result;
}

// 固定初始牌序 1..5，种子 0。两个抽牌阶段都检查牌序和游标，避免平台差异。
TEST(Deck, WaitsUntilTurnLockThenDrawsRemainingCardsBeforeReshuffle)
{
    Battle battle = std::get<Battle>(Battle::create(cards()));
    const Character opening = battle.state().characters.front();
    EXPECT_EQ(ids(opening.hand), (std::vector{CardId{3}, CardId{4}, CardId{2}}));
    EXPECT_EQ(ids(opening.drawPile), (std::vector{CardId{5}, CardId{1}}));
    EXPECT_EQ(opening.shuffleState, 0x78dde6e5fd29f054ULL);

    ASSERT_TRUE(battle.submit(EndTurn{kHero}).accepted);
    EXPECT_EQ(battle.state().phase, Phase::Grace);
    EXPECT_EQ(battle.state().characters.front().hand, opening.hand);
    ASSERT_TRUE(battle.submit(UndoEnd{kHero}).accepted);
    EXPECT_EQ(battle.state().characters.front(), opening);
    ASSERT_TRUE(battle.submit(EndTurn{kHero}).accepted);
    ASSERT_TRUE(battle.submit(Expire{battle.state().window}).accepted);
    const auto& locked = battle.state().characters.front();
    EXPECT_TRUE(locked.hand.empty());
    EXPECT_EQ(locked.discard, opening.hand);
    EXPECT_TRUE(locked.exhausted.empty());

    ASSERT_TRUE(battle.submit(AdvanceEnemy{}).accepted);
    const auto& next = battle.state().characters.front();
    EXPECT_EQ(ids(next.hand), (std::vector{CardId{5}, CardId{1}, CardId{2}}));
    EXPECT_EQ(ids(next.drawPile), (std::vector{CardId{3}, CardId{4}}));
    EXPECT_EQ(next.shuffleState, 0xb54cda58fbbee87eULL);
    EXPECT_TRUE(next.discard.empty());
}

void discardTwo(Battle& battle)
{
    ASSERT_TRUE(battle.submit(Play{kHero, CardId{3}}).accepted);
    ASSERT_TRUE(battle.submit(Play{kHero, CardId{4}}).accepted);
    ASSERT_EQ(battle.state().characters.front().discard.size(), 2U);
}

TEST(Deck, LargeDrawRecyclesExactlyOnceAndNeverDrawsTheCardInUse)
{
    Battle battle = std::get<Battle>(Battle::create(cards()));
    ASSERT_NO_FATAL_FAILURE(discardTwo(battle));
    const Update update = battle.submit(Play{kHero, CardId{2}});
    ASSERT_EQ(update.error, Error::None);
    ASSERT_EQ(update.events.size(), 2U);
    const auto& actor = battle.state().characters.front();
    EXPECT_EQ(std::get<StepFinished>(update.events.back()).result.drawnCards, ids(actor.hand));
    EXPECT_TRUE(actor.drawPile.empty());
    EXPECT_TRUE(actor.discard.empty());
    EXPECT_EQ(ids(actor.exhausted), std::vector<CardId>{CardId{2}});

    const std::vector expected{CardId{1}, CardId{3}, CardId{4}, CardId{5}};
    EXPECT_TRUE(std::ranges::is_permutation(ids(actor.hand), expected));
    for (int turn = 0; turn < 8; ++turn)
    {
        ASSERT_TRUE(battle.submit(EndTurn{kHero}).accepted);
        ASSERT_TRUE(battle.submit(Expire{battle.state().window}).accepted);
        ASSERT_TRUE(battle.submit(AdvanceEnemy{}).accepted);
        const auto& after = battle.state().characters.front();
        auto active = ids(after.hand);
        active.push_back(after.drawPile.at(0).id);
        EXPECT_TRUE(std::ranges::is_permutation(active, expected));
        EXPECT_TRUE(after.discard.empty());
        EXPECT_EQ(ids(after.exhausted), std::vector<CardId>{CardId{2}});
    }
}

TEST(Deck, RollsBackDiscardReshuffleAndRandomCursorOnFailedDrawCombo)
{
    auto setup = cards();
    setup.cards.back().steps.push_back(GainEnergy{std::numeric_limits<int>::max()});
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_NO_FATAL_FAILURE(discardTwo(battle));
    const BattleState before = battle.state();
    const Update update = battle.submit(Play{kHero, CardId{2}});
    EXPECT_EQ(update.error, Error::Overflow);
    EXPECT_FALSE(update.accepted);
    EXPECT_TRUE(update.events.empty());
    EXPECT_EQ(battle.state(), before);
}

TEST(Deck, LostTargetRefundsUnspentExhaustCardAndSuccessfulAttackExhaustsIt)
{
    auto setup = cards();
    setup.cards = {{kShield, 1, {Attack{20}}, 0, true}};
    auto& hero = setup.characters.front();
    hero.drawPile = {{CardId{1}, kShield}};
    const CharacterId second{5};
    Character partner{second};
    partner.handSize = 1;
    partner.drawPile = {{CardId{2}, kShield}};
    setup.characters.push_back(partner);
    setup.enemies.push_back(Enemy{EnemyId{2}});
    Battle battle = std::get<Battle>(Battle::create(setup));
    ASSERT_TRUE(battle.submit(Play{second, CardId{2}, kEnemy}).accepted);
    ASSERT_TRUE(battle.submit(Play{kHero, CardId{1}, kEnemy}).accepted);
    const auto& actors = battle.state().characters;
    EXPECT_EQ(ids(actors.front().exhausted), std::vector<CardId>{CardId{1}});
    EXPECT_EQ(actors.back().hand, partner.drawPile);
    EXPECT_EQ(actors.back().energy, 1);
    EXPECT_TRUE(actors.back().exhausted.empty());
}

TEST(Deck, RejectsInvalidOpeningZones)
{
    auto setup = cards();
    auto& hero = setup.characters.front();
    hero.handSize = -1;
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
    hero.handSize = 3;
    for (auto* pile : {&hero.hand, &hero.discard, &hero.exhausted})
    {
        pile->push_back({CardId{99}, kShield});
        EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
        pile->clear();
    }
    hero.drawPile.clear();
    EXPECT_EQ(std::get<Error>(Battle::create(setup)), Error::InvalidSetup);
}
} // namespace
} // namespace milk::battle

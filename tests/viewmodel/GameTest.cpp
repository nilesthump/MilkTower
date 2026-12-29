#include "TowerFile.hpp"

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/viewmodel/Game.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace milk::viewmodel
{
namespace
{
using application::RunPhase;
using battle::DefinitionId;
using battle::Phase;

class GameScreen : public testing::Test
{
protected:
    void SetUp() override
    {
        const std::filesystem::path root{MILK_CONTENT_DIR};
        content::CatalogLoader loader;
        const auto error = loader.reload(root / "cards");
        ASSERT_FALSE(error) << error->message;
        const auto catalog = loader.current();
        const auto loaded =
            game::loadTower(root.parent_path() / "tests/lan/TowerV1.json", *catalog);
        ASSERT_TRUE(std::holds_alternative<application::RunSetup>(loaded))
            << std::get<std::string>(loaded);
        mSetup = std::get<application::RunSetup>(loaded);
        for (const auto& card : catalog->cards())
        {
            mNames.emplace(card.id, catalog->name(card.id));
        }
    }

    application::RunSetup mSetup;
    Names mNames;
};

bool has(const Game& game, Action action)
{
    const auto frame = game.screen();
    return std::ranges::find(frame.buttons, action, &Button::action) != frame.buttons.end();
}

// 查找当前帧按钮的实际坐标，再通过公开的命中测试分发。按钮不存在时终止当前用例。
Button findButton(const Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    const auto frame = game.screen();
    for (const auto& button : frame.buttons)
    {
        const auto& rect = button.rect;
        EXPECT_GE(rect.x, 0);
        EXPECT_GE(rect.y, 0);
        EXPECT_GT(rect.w, 0);
        EXPECT_GT(rect.h, 0);
        EXPECT_LE(rect.x + rect.w, 1280);
        EXPECT_LE(rect.y + rect.h, 720);
    }
    for (const auto& button : frame.buttons)
    {
        if (button.action == action && (!id || button.id == id))
        {
            return button;
        }
    }
    throw std::runtime_error("未显示按钮 " + std::to_string(static_cast<int>(action)) + " 编号 " +
                             std::to_string(id.value_or(0)));
}

void tap(Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    const auto rect = findButton(game, action, id).rect;
    game.tap(rect.x + rect.w / 2, rect.y + rect.h / 2);
}

bool hasSprite(const Game& game, std::string_view key)
{
    return std::ranges::any_of(game.screen().items,
                               [key](const Item& item)
                               {
                                   return item.kind == Kind::Sprite && item.value == key;
                               });
}

// 保留绘制顺序，末项是重叠时最先响应点击的牌。
std::vector<Button> handButtons(const Game& game)
{
    std::vector<Button> cards;
    for (const auto& button : game.screen().buttons)
    {
        if (button.action == Action::Select)
        {
            cards.push_back(button);
        }
    }
    return cards;
}

Button focusedCard(const Game& game)
{
    const auto cards = handButtons(game);
    if (cards.empty())
    {
        throw std::runtime_error("未显示手牌");
    }
    return cards.back();
}

TEST_F(GameScreen, FiveHeroesShareTheSameRouteDeckAndOpeningBattle)
{
    constexpr std::array kSprites{"frog", "egg", "mouse", "chicken", "dog"};
    Game baseline(mSetup, mNames);
    const auto initial = baseline.run().state();
    tap(baseline, Action::Route, 11);
    ASSERT_NE(baseline.run().battleState(), nullptr);
    EXPECT_TRUE(hasSprite(baseline, "frog"));

    for (std::uint32_t id = 0; id < kSprites.size(); ++id)
    {
        SCOPED_TRACE(kSprites[id]);
        Game game(mSetup, mNames);
        EXPECT_EQ(std::ranges::count(game.screen().buttons, Action::ChooseHero, &Button::action),
                  5);
        tap(game, Action::ChooseHero, id == 0 ? 1 : 0);
        tap(game, Action::ChooseHero, id);
        EXPECT_EQ(game.run().state().choices, initial.choices);
        EXPECT_EQ(game.run().state().deck, initial.deck);
        EXPECT_TRUE(game.run().state().path.empty());
        tap(game, Action::Route, 11);
        ASSERT_NE(game.run().battleState(), nullptr);
        EXPECT_FALSE(has(game, Action::ChooseHero));
        EXPECT_TRUE(hasSprite(game, kSprites[id]));
        EXPECT_EQ(*game.run().battleState(), *baseline.run().battleState());
    }
}

TEST_F(GameScreen, DeckOverlayBlocksHeroChangesAndRestartAllowsReselection)
{
    Game game(mSetup, mNames);
    EXPECT_FALSE(game.screen().settingsPanel);
    tap(game, Action::Restart);
    EXPECT_TRUE(game.screen().settingsPanel);
    game.back();
    tap(game, Action::ChooseHero, 2);
    const auto covered = findButton(game, Action::ChooseHero, 4).rect;
    tap(game, Action::Deck);
    EXPECT_FALSE(has(game, Action::ChooseHero));
    game.tap(covered.x + covered.w / 2, covered.y + covered.h / 2);
    game.back();
    tap(game, Action::Route, 11);
    EXPECT_TRUE(hasSprite(game, "mouse"));
    tap(game, Action::Restart);
    EXPECT_TRUE(game.screen().settingsPanel);
    tap(game, Action::NewRun);
    tap(game, Action::ChooseHero, 4);
    tap(game, Action::Route, 11);
    EXPECT_TRUE(hasSprite(game, "dog"));
}

TEST_F(GameScreen, SelectedCardHitsOnlyChosenTargetAndCancelSpendsNothing)
{
    mSetup.deck = {DefinitionId{2}, DefinitionId{2}, DefinitionId{2}};
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    const auto opening = *game.run().battleState();
    ASSERT_EQ(opening.enemies.size(), 2U);
    tap(game, Action::Select, 2);
    EXPECT_TRUE(has(game, Action::Target));
    EXPECT_FALSE(has(game, Action::Use));
    const auto frame = game.screen();
    const auto cap = std::ranges::find(frame.items, "cap", &Item::value);
    const auto bat = std::ranges::find(frame.items, "bat", &Item::value);
    ASSERT_NE(cap, frame.items.end());
    ASSERT_NE(bat, frame.items.end());
    EXPECT_GT(cap->rect.w, bat->rect.w);
    EXPECT_GT(cap->rect.y + cap->rect.h, bat->rect.y + bat->rect.h);
    EXPECT_TRUE(findButton(game, Action::Target, 1)
                    .contains(cap->rect.x + cap->rect.w / 2, cap->rect.y + cap->rect.h / 2));
    EXPECT_TRUE(findButton(game, Action::Target, 2)
                    .contains(bat->rect.x + bat->rect.w / 2, bat->rect.y + bat->rect.h / 2));
    game.back();
    EXPECT_FALSE(has(game, Action::Target));
    EXPECT_EQ(*game.run().battleState(), opening);
    tap(game, Action::Select, 2);
    tap(game, Action::Inspect);
    EXPECT_FALSE(has(game, Action::Target));
    game.back();
    tap(game, Action::Target, 2);
    const auto& result = *game.run().battleState();
    const auto& hero = result.characters.front();
    EXPECT_EQ(result.enemies.front(), opening.enemies.front());
    EXPECT_EQ(result.enemies.back().body.health, opening.enemies.back().body.health - 10);
    EXPECT_EQ(hero.energy, mSetup.energy - 1);
    ASSERT_EQ(hero.discard.size(), 1U);
    EXPECT_EQ(hero.discard.front().id, battle::CardId{2});
    EXPECT_FALSE(has(game, Action::Target));
}

TEST_F(GameScreen, UntargetedCardsUseOnlyOneConfirmationForSelfAndAreaEffects)
{
    mSetup.deck = {DefinitionId{201}, DefinitionId{102}, DefinitionId{2}};
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    const auto opening = *game.run().battleState();
    tap(game, Action::Select, 1);
    EXPECT_FALSE(has(game, Action::Target));
    tap(game, Action::Use);
    EXPECT_EQ(game.run().battleState()->characters.front().body.shields, 1);
    EXPECT_EQ(game.run().battleState()->enemies, opening.enemies);

    tap(game, Action::Select, 2);
    EXPECT_FALSE(has(game, Action::Target));
    tap(game, Action::Use);
    const auto& state = *game.run().battleState();
    EXPECT_EQ(state.characters.front().body.shields, 2);
    EXPECT_EQ(state.characters.front().energy, mSetup.energy - 1);
    ASSERT_EQ(state.enemies.size(), 2U);
    EXPECT_EQ(state.enemies[0].body.health, opening.enemies[0].body.health - 4);
    EXPECT_EQ(state.enemies[1].body.health, opening.enemies[1].body.health - 4);
}

TEST_F(GameScreen, BattleFrameKeepsTheRaisedCardAndBindsActorsWithoutTargetControls)
{
    mSetup.deck = {DefinitionId{2}, DefinitionId{3}};
    Game game(mSetup, mNames);
    EXPECT_TRUE(game.battleFrame().items.empty());
    tap(game, Action::ChooseHero, 2);
    tap(game, Action::Route, 11);
    tap(game, Action::Select, 1);
    const auto frame = game.battleFrame();
    EXPECT_TRUE(frame.buttons.empty());
    ASSERT_EQ(frame.hand.size(), 2U);
    EXPECT_TRUE(frame.hand.back().raised);
    EXPECT_EQ(frame.hand.back().id, 1U);
    constexpr std::array names{"mouse", "cap", "bat"};
    for (int actor = 0; actor < 3; ++actor)
    {
        const auto part = [&](ActorPart expected)
        {
            return std::ranges::find_if(frame.items,
                                        [=](const Item& item)
                                        {
                                            return item.actor == actor && item.part == expected;
                                        });
        };
        const auto body = part(ActorPart::Body);
        ASSERT_NE(body, frame.items.end());
        EXPECT_EQ(body->value, names[actor]);
        EXPECT_NE(part(ActorPart::Shadow), frame.items.end());
        EXPECT_NE(part(ActorPart::Hud), frame.items.end());
        EXPECT_NE(part(ActorPart::HealthText), frame.items.end());
        EXPECT_EQ(part(ActorPart::HealthBar) != frame.items.end(), actor != 0);
    }
    EXPECT_TRUE(has(game, Action::Target));
    EXPECT_TRUE(game.takePlayback().empty());
}

TEST_F(GameScreen, PlaybackGroupsAreaWavesAndKeepsEnemySlotsAcrossDeathsAndVictory)
{
    auto& enemies = mSetup.nodes.front().enemies;
    enemies.at(0).id = battle::EnemyId{31};
    enemies.at(1).id = battle::EnemyId{7};
    enemies.at(0).body.health = 2;
    mSetup.deck = {DefinitionId{102}, DefinitionId{202}};
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    tap(game, Action::Select, 1);
    tap(game, Action::Use);
    const auto state = *game.run().battleState();
    const auto waves = game.takePlayback();
    ASSERT_EQ(waves.size(), 2U);
    EXPECT_EQ(waves[0].source, 0);
    ASSERT_EQ(waves[0].impacts.size(), 2U);
    EXPECT_EQ(waves[0].impacts[0].target, 1);
    EXPECT_TRUE(waves[0].impacts[0].died);
    EXPECT_EQ(waves[0].impacts[1].target, 2);
    EXPECT_EQ(waves[0].impacts[1].hp, 16);
    ASSERT_EQ(waves[1].impacts.size(), 1U);
    EXPECT_EQ(waves[1].impacts[0].target, 2);
    EXPECT_EQ(waves[1].impacts[0].hp, 14);
    EXPECT_TRUE(game.takePlayback().empty());
    EXPECT_EQ(*game.run().battleState(), state);

    tap(game, Action::Select, 2);
    const auto before = game.battleFrame();
    tap(game, Action::Use);
    ASSERT_EQ(game.run().state().phase, RunPhase::Reward);
    EXPECT_TRUE(game.battleFrame().items.empty());
    const auto bat = std::ranges::find(before.items, "bat", &Item::value);
    ASSERT_NE(bat, before.items.end());
    EXPECT_EQ(bat->actor, 2);
    const auto last = game.takePlayback();
    ASSERT_EQ(last.size(), 1U);
    ASSERT_EQ(last[0].impacts.size(), 1U);
    EXPECT_EQ(last[0].impacts[0].target, 2);
    EXPECT_EQ(last[0].impacts[0].loss, 14);
    EXPECT_TRUE(last[0].impacts[0].died);
}

TEST_F(GameScreen, PlaybackPreservesEachHitDeathReactionAndRevival)
{
    auto& body = mSetup.nodes.front().enemies.at(0).body;
    body.health = 4;
    body.shields = 1;
    body.deathDamage = 2;
    body.reviveHealth = 3;
    mSetup.deck = {DefinitionId{1}, DefinitionId{3}};
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    tap(game, Action::Select, 1);
    tap(game, Action::Target, 1);
    const auto beats = game.takePlayback();
    constexpr std::array health{4, 2, 0, 38, 3, 1, 0, 36};
    ASSERT_EQ(beats.size(), health.size());
    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        SCOPED_TRACE(i);
        ASSERT_EQ(beats[i].impacts.size(), 1U);
        const auto& hit = beats[i].impacts.front();
        EXPECT_EQ(beats[i].source, (i == 3 || i == 4 || i == 7) ? 1 : 0);
        EXPECT_EQ(hit.target, (i == 3 || i == 7) ? 0 : 1);
        EXPECT_EQ(hit.hp, health[i]);
        EXPECT_EQ(hit.maxHp, hit.target == 0 ? 40 : 16);
        EXPECT_EQ(hit.died, i == 2 || i == 6);
        EXPECT_EQ(hit.shield, i == 0);
        EXPECT_EQ(hit.revived, i == 4);
    }
}

TEST_F(GameScreen, PlaybackIncludesAutomaticEnemyTurnAndHeroDeathAfterCastingShield)
{
    mSetup.deck = {DefinitionId{201}, DefinitionId{2}};
    mSetup.energy = 1;
    mSetup.maxHealth = 4;
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    tap(game, Action::Select, 1);
    tap(game, Action::Use);
    ASSERT_EQ(game.run().state().phase, RunPhase::Defeat);
    const auto beats = game.takePlayback();
    ASSERT_EQ(beats.size(), 3U);
    EXPECT_EQ(beats[0].source, 0);
    EXPECT_TRUE(beats[0].impacts.empty());
    EXPECT_EQ(beats[0].shields, 1);
    EXPECT_EQ(beats[1].source, 1);
    ASSERT_EQ(beats[1].impacts.size(), 1U);
    EXPECT_TRUE(beats[1].impacts[0].shield);
    EXPECT_EQ(beats[1].impacts[0].hp, 4);
    EXPECT_EQ(beats[2].source, 2);
    ASSERT_EQ(beats[2].impacts.size(), 1U);
    EXPECT_EQ(beats[2].impacts[0].target, 0);
    EXPECT_EQ(beats[2].impacts[0].hp, 0);
    EXPECT_TRUE(beats[2].impacts[0].died);
}

TEST_F(GameScreen, NextSubmissionReplacesUnreadPlaybackAndHealingUsesActualGain)
{
    mSetup.deck = {DefinitionId{203}, DefinitionId{2}};
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    tap(game, Action::End);
    tap(game, Action::Confirm);
    EXPECT_EQ(game.run().state().health, 33);
    tap(game, Action::Select, 1);
    tap(game, Action::Use);
    const auto cast = game.takePlayback();
    ASSERT_EQ(cast.size(), 1U);
    EXPECT_TRUE(cast.front().impacts.empty());
    EXPECT_EQ(cast.front().heal, 7);
    EXPECT_TRUE(game.takePlayback().empty());
}

TEST_F(GameScreen, EndCanBeUndoneAndConfirmationAdvancesOneTurn)
{
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    const auto opening = *game.run().battleState();
    tap(game, Action::End);
    ASSERT_EQ(game.run().battleState()->phase, Phase::Grace);
    EXPECT_FALSE(has(game, Action::Select));
    tap(game, Action::Undo);
    EXPECT_EQ(game.run().battleState()->characters, opening.characters);
    tap(game, Action::End);
    game.back();
    EXPECT_EQ(game.run().battleState()->phase, Phase::Choosing);
    tap(game, Action::End);
    tap(game, Action::Confirm);
    EXPECT_EQ(game.run().battleState()->turn, 2U);
    EXPECT_EQ(game.run().state().health, mSetup.maxHealth - 7);
    EXPECT_FALSE(has(game, Action::Confirm));
    EXPECT_TRUE(has(game, Action::Select));
}

TEST_F(GameScreen, OverlaysBlockUnderlyingInputsAndRestartNeedsConfirmation)
{
    Game game(mSetup, mNames);
    tap(game, Action::Deck);
    EXPECT_FALSE(has(game, Action::Route));
    tap(game, Action::Next);
    tap(game, Action::Previous);
    tap(game, Action::Close);
    tap(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    const auto opening = *game.run().battleState();
    for (const auto action : {Action::Deck, Action::Draw, Action::Discard, Action::Exhaust})
    {
        tap(game, action);
        EXPECT_FALSE(has(game, Action::End));
        EXPECT_FALSE(has(game, Action::Select));
        tap(game, Action::Close);
        EXPECT_EQ(*game.run().battleState(), opening);
    }
    tap(game, Action::Restart);
    EXPECT_FALSE(has(game, Action::End));
    game.back();
    EXPECT_EQ(*game.run().battleState(), opening);
    tap(game, Action::Restart);
    tap(game, Action::NewRun);
    EXPECT_EQ(game.run().state().phase, RunPhase::Map);
    EXPECT_TRUE(game.run().state().path.empty());
    EXPECT_EQ(game.run().battleState(), nullptr);
    EXPECT_TRUE(has(game, Action::Route));
}

TEST_F(GameScreen, UnaffordableSelectionCannotBeSubmitted)
{
    mSetup.deck = {DefinitionId{202}, DefinitionId{2}};
    mSetup.energy = 1;
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    const auto opening = *game.run().battleState();
    tap(game, Action::Select, 1);
    EXPECT_FALSE(has(game, Action::Target));
    EXPECT_FALSE(has(game, Action::Use));
    tap(game, Action::Cancel);
    EXPECT_EQ(*game.run().battleState(), opening);
    tap(game, Action::Select, 2);
    EXPECT_TRUE(has(game, Action::Target));
}

TEST(HandHit, RotatedButtonUsesTheActualCardOutline)
{
    Button card{{40, 80, 120, 40}, Action::Select};
    card.angle = 45;
    EXPECT_TRUE(card.contains(100, 100));
    EXPECT_TRUE(card.contains(132, 132));
    EXPECT_FALSE(card.contains(132, 68));
    EXPECT_FALSE(card.contains(140, 100));
}

TEST_F(GameScreen, CurvedHandSelectsTheUpperCardAtAnOverlap)
{
    mSetup.deck.assign(5, DefinitionId{2});
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    const auto cards = handButtons(game);
    ASSERT_EQ(cards.size(), 5U);
    const auto& center = cards.back();
    const auto [left, right] = std::ranges::minmax_element(cards,
                                                           {},
                                                           [](const Button& card)
                                                           {
                                                               return card.rect.x + card.rect.w / 2;
                                                           });
    EXPECT_LT(left->angle, 0);
    EXPECT_GT(right->angle, 0);
    EXPECT_LT(center.rect.y, left->rect.y);
    EXPECT_LT(center.rect.y, right->rect.y);

    const auto& r = center.rect;
    for (int y = r.y; y < r.y + r.h; ++y)
    {
        for (int x : {r.x + 1, r.x + r.w - 2})
        {
            const bool overlap =
                std::ranges::any_of(cards,
                                    [&](const Button& card)
                                    {
                                        return card.id != center.id && card.contains(x, y);
                                    });
            if (overlap && center.contains(x, y))
            {
                game.tap(x, y);
                tap(game, Action::Target, 1);
                const auto& discard = game.run().battleState()->characters.front().discard;
                ASSERT_EQ(discard.size(), 1U);
                EXPECT_EQ(discard.front().id, battle::CardId{center.id});
                return;
            }
        }
    }
    FAIL() << "中央牌与相邻牌没有可验证的重叠区域";
}

TEST_F(GameScreen, WheelWrapsAndPlaysTheSelectedInstanceOfSixIdenticalCards)
{
    mSetup.deck.assign(6, DefinitionId{2});
    mSetup.handSize = 6;
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    const auto opening = *game.run().battleState();
    const auto& hand = opening.characters.front().hand;
    const auto last = static_cast<std::uint32_t>(hand.at(5).id);
    const auto initial = handButtons(game);
    ASSERT_EQ(initial.size(), 5U);
    EXPECT_EQ(initial.back().id, static_cast<std::uint32_t>(hand.at(2).id));
    EXPECT_EQ(std::ranges::find(initial, last, &Button::id), initial.end());
    tap(game, Action::Select, initial.back().id);
    ASSERT_TRUE(has(game, Action::Target));
    tap(game, Action::Next);
    EXPECT_FALSE(has(game, Action::Target));
    EXPECT_EQ(focusedCard(game).id, static_cast<std::uint32_t>(hand.at(3).id));
    const auto edge = findButton(game, Action::Select, last);
    tap(game, Action::Select, last);
    const auto raised = focusedCard(game);
    EXPECT_EQ(raised.id, last);
    EXPECT_EQ(raised.angle, 0);
    EXPECT_LT(raised.rect.y, edge.rect.y);
    tap(game, Action::Previous);
    EXPECT_FALSE(has(game, Action::Target));
    EXPECT_TRUE(game.rotateHand(2));
    EXPECT_EQ(focusedCard(game).id, static_cast<std::uint32_t>(hand.front().id));
    EXPECT_TRUE(game.rotateHand(-1));
    EXPECT_EQ(focusedCard(game).id, last);
    EXPECT_EQ(*game.run().battleState(), opening);
    tap(game, Action::Select, last);
    tap(game, Action::Target);
    const auto& hero = game.run().battleState()->characters.front();
    ASSERT_EQ(hero.discard.size(), 1U);
    EXPECT_EQ(hero.discard.front(), hand.at(5));
    EXPECT_EQ(handButtons(game).size(), 5U);
    EXPECT_TRUE(has(game, Action::Previous));
    EXPECT_TRUE(has(game, Action::Next));
}

TEST_F(GameScreen, WheelIsBlockedByOverlaysAndGraceThenFollowsTheNewHand)
{
    mSetup.deck.assign(10, DefinitionId{2});
    Game game(mSetup, mNames);
    EXPECT_FALSE(game.rotateHand(1));
    tap(game, Action::Route, 11);
    ASSERT_TRUE(game.rotateHand(-1));
    const auto focus = focusedCard(game).id;
    tap(game, Action::Select, focus);
    tap(game, Action::Inspect);
    EXPECT_FALSE(game.rotateHand(1));
    game.back();
    EXPECT_TRUE(has(game, Action::Target));
    EXPECT_EQ(focusedCard(game).id, focus);
    game.back();
    tap(game, Action::End);
    EXPECT_FALSE(game.rotateHand(-1));
    tap(game, Action::Confirm);
    const auto& hand = game.run().battleState()->characters.front().hand;
    ASSERT_EQ(hand.size(), 5U);
    EXPECT_EQ(focusedCard(game).id, static_cast<std::uint32_t>(hand.at(2).id));
    EXPECT_FALSE(has(game, Action::Target));
}

TEST_F(GameScreen, ExhaustThenSkipRewardPreservesPermanentDeck)
{
    mSetup.deck = {DefinitionId{202}, DefinitionId{202}};
    mSetup.energy = 4;
    Game game(mSetup, mNames);
    const auto deck = game.run().state().deck;
    tap(game, Action::Route, 11);
    tap(game, Action::Select);
    tap(game, Action::Use);
    ASSERT_NE(game.run().battleState(), nullptr);
    EXPECT_EQ(game.run().battleState()->characters.front().exhausted.size(), 1U);
    EXPECT_FALSE(game.rotateHand(1));
    EXPECT_FALSE(has(game, Action::Previous));
    EXPECT_FALSE(has(game, Action::Next));
    tap(game, Action::Select);
    tap(game, Action::Use);
    ASSERT_EQ(game.run().state().phase, RunPhase::Reward);
    tap(game, Action::Skip);
    EXPECT_EQ(game.run().state().deck, deck);
    EXPECT_EQ(game.run().state().phase, RunPhase::Map);
}

TEST_F(GameScreen, RepeatedTurnPassesReachDefeatAndAllowANewRun)
{
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    for (int turn = 0; turn < 8 && game.run().state().phase == RunPhase::Battle; ++turn)
    {
        tap(game, Action::End);
        tap(game, Action::Confirm);
    }
    ASSERT_EQ(game.run().state().phase, RunPhase::Defeat);
    EXPECT_FALSE(has(game, Action::Select));
    tap(game, Action::NewRun);
    EXPECT_EQ(game.run().state().health, mSetup.maxHealth);
    EXPECT_EQ(game.run().state().phase, RunPhase::Map);
}

void playFromWheel(Game& game)
{
    auto cards = handButtons(game);
    std::ranges::sort(cards,
                      {},
                      [](const Button& card)
                      {
                          return card.rect.x;
                      });
    for (const auto& button : cards)
    {
        tap(game, Action::Select, button.id);
        if (has(game, Action::Use) || has(game, Action::Target))
        {
            tap(game, has(game, Action::Use) ? Action::Use : Action::Target);
            return;
        }
        tap(game, Action::Cancel);
    }
    tap(game, has(game, Action::Next) ? Action::Next : Action::End);
}

// 从地图选路至通关只依靠界面公开的操作，不直接向 Run 提交命令。
TEST_F(GameScreen, WinsLegacyFourFloorTowerWithOnlyVisibleControls)
{
    Game game(mSetup, mNames);
    tap(game, Action::ChooseHero, 3);
    for (int step = 0; step < 256 && game.run().state().phase != RunPhase::Victory; ++step)
    {
        SCOPED_TRACE(step);
        const auto& state = game.run().state();
        ASSERT_NE(state.phase, RunPhase::Defeat);
        if (!state.path.empty())
        {
            EXPECT_FALSE(has(game, Action::ChooseHero));
        }
        if (state.phase == RunPhase::Map)
        {
            tap(game, Action::Route, state.choices.at(0).value);
        }
        else if (state.phase == RunPhase::Reward)
        {
            tap(game, Action::Take, static_cast<std::uint32_t>(state.rewards.at(0)));
        }
        else if (has(game, Action::Confirm))
        {
            tap(game, Action::Confirm);
        }
        else
        {
            playFromWheel(game);
        }
    }
    ASSERT_EQ(game.run().state().phase, RunPhase::Victory);
    EXPECT_GT(game.run().state().deck.size(), mSetup.deck.size());
    EXPECT_TRUE(hasSprite(game, "chicken"));
    EXPECT_TRUE(std::ranges::any_of(game.screen().items,
                                    [](const Item& item)
                                    {
                                        return item.kind == Kind::Text &&
                                               item.value.find("奶鸡") != std::string::npos;
                                    }));
    tap(game, Action::NewRun);
    EXPECT_EQ(game.run().state().phase, RunPhase::Map);
    EXPECT_EQ(game.run().state().deck.size(), mSetup.deck.size());
    EXPECT_TRUE(has(game, Action::ChooseHero));
    tap(game, Action::Route, 11);
    EXPECT_TRUE(hasSprite(game, "chicken"));
}
TEST_F(GameScreen, GeneratedMapProjectsOpenRoutesAndShowsTheChosenBattle)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    ASSERT_FALSE(loader.reload(root / "cards"));
    const auto loaded = game::loadTower(root / "tower.json", *loader.current());
    ASSERT_TRUE(std::holds_alternative<application::RunSetup>(loaded));
    Game game(std::get<application::RunSetup>(loaded), mNames);
    tap(game, Action::Solo);
    tap(game, Action::DraftNext);
    tap(game, Action::Begin);
    EXPECT_EQ(game.run().nodes().size(), 9U);
    EXPECT_EQ(std::ranges::count(game.screen().buttons, Action::Route, &Button::action), 2);
    tap(game, Action::Route, 12);
    ASSERT_EQ(game.run().state().phase, RunPhase::Battle);
    ASSERT_EQ(game.run().battleState()->enemies.size(), 1U);
    EXPECT_TRUE(game.run().findNode(12)->revealed);
    EXPECT_FALSE(game.run().findNode(22)->revealed);
}
TEST_F(GameScreen, GeneratedRouteOffersAnIndependentShopAndAStoryBallot)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    ASSERT_FALSE(loader.reload(root / "cards"));
    auto setup = std::get<application::RunSetup>(
        game::loadTower(root.parent_path() / "tests/lan/TowerV2.json", *loader.current()));
    setup.loadouts.clear();
    setup.deck.assign(5, DefinitionId{2});
    setup.energy = 5;
    Game game(setup, mNames);
    tap(game, Action::Route, 12);
    for (int i = 0; i < 4; ++i)
    {
        ASSERT_EQ(game.run().state().phase, RunPhase::Battle);
        tap(game, Action::Select, focusedCard(game).id);
        tap(game, Action::Target);
    }
    ASSERT_EQ(game.run().state().phase, RunPhase::Reward);
    tap(game, Action::Skip);
    tap(game, Action::Route, 22);
    ASSERT_EQ(game.run().state().phase, RunPhase::Shop);
    EXPECT_FALSE(has(game, Action::ConfirmOption));
    const auto& offers = game.run().findNode(22)->options;
    const auto offer = std::ranges::find_if(offers,
                                            [](const auto& item)
                                            {
                                                return item.card.has_value();
                                            });
    ASSERT_NE(offer, offers.end());
    const auto price = offer->price;
    const auto bought = *offer->card;
    tap(game, Action::Choose, offer->id);
    EXPECT_EQ(game.run().state().gold, 20);
    tap(game, Action::ConfirmOption);
    EXPECT_EQ(game.run().state().gold, 20 - price);
    EXPECT_EQ(game.run().state().deck.back().definition, bought);
    tap(game, Action::Route, 32);
    ASSERT_EQ(game.run().state().phase, RunPhase::Story);
    EXPECT_EQ(game.run().findNode(32)->options.size(), 2U);
    tap(game, Action::Choose, 2);
    tap(game, Action::ConfirmOption);
    EXPECT_EQ(game.run().state().phase, RunPhase::Map);
    EXPECT_EQ(game.run().state().gold, 28 - price);
    EXPECT_EQ(game.run().state().deck.back().definition, DefinitionId{103});
}

TEST_F(GameScreen, PaidRefreshAndStoryContinuationUseVisibleControls)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    ASSERT_FALSE(loader.reload(root / "cards"));
    auto setup = std::get<application::RunSetup>(
        game::loadTower(root.parent_path() / "tests/lan/TowerV2.json", *loader.current()));
    setup.loadouts.clear();
    setup.deck.assign(5, DefinitionId{2});
    setup.energy = 5;
    Game game(setup, mNames);
    tap(game, Action::Route, 12);
    for (int i = 0; i < 4; ++i)
    {
        tap(game, Action::Select, focusedCard(game).id);
        tap(game, Action::Target);
    }
    tap(game, Action::Skip);
    tap(game, Action::Route, 22);
    tap(game, Action::Choose, game.run().findNode(22)->options.at(0).id);
    ASSERT_TRUE(has(game, Action::ConfirmOption));
    tap(game, Action::Refresh);
    EXPECT_FALSE(has(game, Action::ConfirmOption));
    EXPECT_EQ(game.run().state().gold, 18);
    tap(game, Action::Refresh);
    EXPECT_FALSE(has(game, Action::Refresh));
    EXPECT_EQ(game.run().state().gold, 16);
    tap(game, Action::Choose, 0);
    tap(game, Action::ConfirmOption);
    tap(game, Action::Route, 32);
    tap(game, Action::Choose, 1);
    tap(game, Action::ConfirmOption);
    ASSERT_EQ(game.run().state().phase, RunPhase::Story);
    EXPECT_FALSE(has(game, Action::ConfirmOption));
    EXPECT_EQ(game.run().findNode(32)->storyStep, 10U);
    tap(game, Action::Choose, 11);
    tap(game, Action::ConfirmOption);
    EXPECT_EQ(game.run().state().phase, RunPhase::Map);
    EXPECT_EQ(game.run().state().gold, 18);
    EXPECT_EQ(game.run().state().path.size(), 3U);
}

TEST_F(GameScreen, SoloParticipantCanControlAllFiveCharactersAndVoteOnce)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    ASSERT_FALSE(loader.reload(root / "cards"));
    auto setup = std::get<application::RunSetup>(
        game::loadTower(root.parent_path() / "tests/lan/TowerV2.json", *loader.current()));
    setup.loadouts.clear();
    setup.deck.assign(5, DefinitionId{2});
    Game game(setup, mNames);
    for (std::size_t size = 2; size <= 5; ++size)
    {
        tap(game, Action::TeamSize);
        ASSERT_EQ(game.run().seats(), size);
    }
    tap(game, Action::Route, 11);
    ASSERT_EQ(game.run().state().phase, RunPhase::Battle);
    tap(game, Action::SwitchSeat, 4);
    tap(game, Action::Select, focusedCard(game).id);
    tap(game, Action::Target, 1);
    const auto& pending = game.run().battleState()->pending;
    ASSERT_EQ(pending.size(), 1U);
    EXPECT_EQ(pending.front().source, battle::CharacterId{5});
    tap(game, Action::SwitchSeat, 0);
    EXPECT_TRUE(has(game, Action::Select));
}
} // namespace
} // namespace milk::viewmodel

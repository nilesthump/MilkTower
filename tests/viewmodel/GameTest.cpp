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
        const auto loaded = game::loadTower(root / "tower.json", *catalog);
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
    tap(game, Action::ChooseHero, 2);
    const auto covered = findButton(game, Action::ChooseHero, 4).rect;
    tap(game, Action::Deck);
    EXPECT_FALSE(has(game, Action::ChooseHero));
    game.tap(covered.x + covered.w / 2, covered.y + covered.h / 2);
    game.back();
    tap(game, Action::Route, 11);
    EXPECT_TRUE(hasSprite(game, "mouse"));
    tap(game, Action::Restart);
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

TEST_F(GameScreen, HandPaginationUsesTheInstanceShownOnTheSecondPage)
{
    mSetup.deck.assign(6, DefinitionId{2});
    mSetup.handSize = 6;
    Game game(mSetup, mNames);
    tap(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    const auto last = game.run().battleState()->characters.front().hand.at(5);
    tap(game, Action::Select);
    ASSERT_TRUE(has(game, Action::Target));
    tap(game, Action::Next);
    EXPECT_FALSE(has(game, Action::Target));
    tap(game, Action::Select, static_cast<std::uint32_t>(last.id));
    tap(game, Action::Previous);
    EXPECT_FALSE(has(game, Action::Target));
    tap(game, Action::Next);
    tap(game, Action::Select, static_cast<std::uint32_t>(last.id));
    tap(game, Action::Target);
    const auto& hero = game.run().battleState()->characters.front();
    ASSERT_EQ(hero.discard.size(), 1U);
    EXPECT_EQ(hero.discard.front(), last);
    EXPECT_FALSE(has(game, Action::Previous));
    EXPECT_FALSE(has(game, Action::Next));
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

void playFromPage(Game& game)
{
    const auto frame = game.screen();
    for (const auto& button : frame.buttons)
    {
        if (button.action != Action::Select)
        {
            continue;
        }
        tap(game, Action::Select, button.id);
        if (has(game, Action::Use) || has(game, Action::Target))
        {
            tap(game, has(game, Action::Use) ? Action::Use : Action::Target);
            return;
        }
        tap(game, Action::Cancel);
    }
    tap(game, Action::Next);
}

// 从地图选路至通关只依靠界面公开的操作，不直接向 Run 提交命令。
TEST_F(GameScreen, WinsShippedTowerWithOnlyVisibleControls)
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
            tap(game, Action::Route, state.choices.at(0));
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
            playFromPage(game);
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
} // namespace
} // namespace milk::viewmodel

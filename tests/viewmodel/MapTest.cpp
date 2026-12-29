#include "TowerFile.hpp"

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/viewmodel/Game.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace milk::viewmodel
{
namespace
{
Game expedition(bool quickBattle = false)
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    if (loader.reload(root / "cards"))
    {
        throw std::runtime_error("无法读取牌组");
    }
    const auto catalog = loader.current();
    Names names;
    for (const auto& card : catalog->cards())
    {
        names.emplace(card.id, catalog->name(card.id));
    }
    auto loaded = game::loadTower(root / "tower.json", *catalog);
    auto setup = std::get<application::RunSetup>(loaded);
    if (quickBattle)
    {
        for (auto& card : setup.cards)
        {
            card.steps = {battle::Attack{1000, 2, battle::Target::AllEnemies}};
            card.cost = 1;
            card.rules.clear();
        }
    }
    return Game(std::move(setup), std::move(names));
}

bool shown(const Screen& screen, Action action)
{
    return std::ranges::find(screen.buttons, action, &Button::action) != screen.buttons.end();
}

bool includes(const Screen& screen, std::string_view label)
{
    return std::ranges::any_of(screen.items,
                               [&](const Item& item)
                               {
                                   return item.kind == Kind::Text &&
                                          item.value.find(label) != std::string::npos;
                               });
}

void press(Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    for (const auto& button : game.screen().buttons)
    {
        if (button.action == action && (!id || button.id == *id))
        {
            const auto& rect = button.rect;
            game.tap(rect.x + rect.w / 2, rect.y + rect.h / 2);
            return;
        }
    }
    throw std::runtime_error("缺少操作 " + std::to_string(static_cast<int>(action)));
}

void campaignMap(const Screen& map)
{
    for (const auto action : {Action::Inventory,
                              Action::Treasures,
                              Action::RemoveCard,
                              Action::Deck,
                              Action::Wallet,
                              Action::Restart})
    {
        EXPECT_TRUE(shown(map, action));
    }
    for (const auto action :
         {Action::ChooseHero, Action::TeamSize, Action::Lan, Action::Deposit, Action::Withdraw})
    {
        EXPECT_FALSE(shown(map, action));
    }
    for (const auto& item : map.items)
    {
        if (item.kind == Kind::Sprite)
        {
            for (const auto hero : kHeroes)
            {
                EXPECT_NE(item.value, hero.sprite);
            }
        }
    }
    EXPECT_FALSE(includes(map, "队伍余额"));
    EXPECT_TRUE(includes(map, "第 1 / 3 层"));
    EXPECT_TRUE(includes(map, "本层目标"));
    EXPECT_TRUE(includes(map, "湿地 · 阵雨"));
    EXPECT_TRUE(includes(map, "雨中回复 19"));
    EXPECT_TRUE(includes(map, "地面怪开场加 1 层盾"));
    EXPECT_EQ(std::ranges::count(map.buttons, Action::Route, &Button::action), 2);
    for (std::size_t i = 0; i < map.buttons.size(); ++i)
    {
        const auto rect = map.buttons[i].rect;
        EXPECT_GE(rect.x, 0);
        EXPECT_GE(rect.y, 0);
        EXPECT_LE(rect.x + rect.w, 1280);
        EXPECT_LE(rect.y + rect.h, 720);
        for (std::size_t j = i + 1; j < map.buttons.size(); ++j)
        {
            const auto other = map.buttons[j].rect;
            EXPECT_TRUE(rect.x + rect.w <= other.x || rect.y + rect.h <= other.y ||
                        other.x + other.w <= rect.x || other.y + other.h <= rect.y);
        }
    }
}

TEST(CampaignMap, ShowsWeatherAndServiceActionsOnlyAfterDraft)
{
    auto game = expedition();
    EXPECT_FALSE(shown(game.screen(), Action::Route));
    press(game, Action::Solo);
    press(game, Action::DraftNext);
    press(game, Action::ChooseHero, 0);
    press(game, Action::Begin);
    campaignMap(game.screen());
    for (const auto action : {Action::Inventory,
                              Action::Treasures,
                              Action::RemoveCard,
                              Action::Deck,
                              Action::Wallet,
                              Action::Restart})
    {
        SCOPED_TRACE(static_cast<int>(action));
        press(game, action);
        EXPECT_FALSE(shown(game.screen(), Action::Route));
        game.back();
        EXPECT_TRUE(shown(game.screen(), Action::Route));
    }
    press(game, Action::Route, 11);
    ASSERT_NE(game.run().battleState(), nullptr);
    EXPECT_TRUE(game.run().battleState()->enemies[0].rainShield);
    EXPECT_FALSE(game.run().battleState()->enemies[1].rainShield);
}

TEST(CampaignMap, ShopAndStoryInspectionNeverSelectsOrBuysTheCard)
{
    auto game = expedition(true);
    press(game, Action::Solo);
    press(game, Action::DraftNext);
    press(game, Action::ChooseHero, 0);
    press(game, Action::Begin);
    press(game, Action::Route, 12);
    const auto frame = game.screen();
    const auto card = std::find_if(frame.buttons.rbegin(),
                                   frame.buttons.rend(),
                                   [](const auto& b)
                                   {
                                       return b.action == Action::Select;
                                   });
    ASSERT_NE(card, frame.buttons.rend());
    press(game, Action::Select, card->id);
    press(game, Action::Use);
    ASSERT_EQ(game.run().state().phase, application::RunPhase::Reward);
    press(game, Action::Skip);
    for (auto id : {22U, 32U})
    {
        press(game, Action::Route, id);
        const auto balance = game.run().balance(0);
        const auto size = game.run().state().deck.size();
        const auto& choices = game.run().findNode(id)->options;
        const auto choice = std::ranges::find_if(choices,
                                                 [](const auto& opt)
                                                 {
                                                     return opt.card.has_value();
                                                 });
        ASSERT_NE(choice, choices.end());
        ASSERT_FALSE(game.run().state().option);
        press(game, Action::InspectPile, static_cast<std::uint32_t>(*choice->card));
        EXPECT_TRUE(includes(game.screen(), "点能量"));
        EXPECT_FALSE(shown(game.screen(), Action::Choose));
        game.back();
        EXPECT_FALSE(game.run().state().option);
        press(game, Action::Choose, choice->id);
        press(game, Action::InspectPile, static_cast<std::uint32_t>(*choice->card));
        game.back();
        EXPECT_EQ(game.run().state().option, choice->id);
        EXPECT_EQ(game.run().balance(0), balance);
        EXPECT_EQ(game.run().state().deck.size(), size);
        press(game, Action::Choose, 0);
        press(game, Action::ConfirmOption);
    }
}

TEST(CampaignMap, MultipleCharactersCanSwitchByNameWithoutReopeningDraft)
{
    auto game = expedition();
    press(game, Action::Solo);
    press(game, Action::TeamSize, 2);
    press(game, Action::DraftNext);
    press(game, Action::ChooseHero, 0);
    press(game, Action::Begin);
    ASSERT_EQ(game.run().seats(), 2U);
    campaignMap(game.screen());
    press(game, Action::SwitchSeat, 1);
    campaignMap(game.screen());
    EXPECT_EQ(game.run().balance(0), game.run().balance(1));
}
} // namespace
} // namespace milk::viewmodel

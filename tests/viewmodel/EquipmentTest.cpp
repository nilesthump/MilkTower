#include "Package.hpp"

#include "milk/application/Economy.hpp"
#include "milk/application/Run.hpp"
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

namespace milk::viewmodel
{
namespace
{
game::Content rules()
{
    auto content =
        game::loadBundle(game::bundle(MILK_CONTENT_DIR), std::filesystem::temp_directory_path())
            .value();
    // 缩短战斗，但使用真实的地图、掉落、选牌和背包交互。
    for (auto& definition : content.first.cards)
    {
        definition.cost = 1;
        definition.rules.clear();
        definition.steps = {battle::Attack{1000, 2, battle::Target::AllEnemies}};
    }
    content.first.world.shopWeight = 0;
    content.first.world.storyWeight = 0;
    return content;
}

bool hasAction(const Game& game, Action action)
{
    const auto screen = game.screen();
    return std::ranges::find(screen.buttons, action, &Button::action) != screen.buttons.end();
}

bool shows(const Game& game, std::string_view phrase)
{
    return std::ranges::any_of(game.screen().items,
                               [&](const Item& item)
                               {
                                   return item.kind == Kind::Text &&
                                          item.value.find(phrase) != std::string::npos;
                               });
}

void press(Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    const auto screen = game.screen();
    for (const auto& button : screen.buttons)
    {
        if (button.action == action && (!id || button.id == *id))
        {
            const auto& r = button.rect;
            EXPECT_GE(r.x, 0);
            EXPECT_GE(r.y, 0);
            EXPECT_LE(r.x + r.w, 1280);
            EXPECT_LE(r.y + r.h, 720);
            game.tap(r.x + r.w / 2, r.y + r.h / 2);
            return;
        }
    }
    throw std::logic_error("未找到控件 " + std::to_string(static_cast<int>(action)) + " 目标 " +
                           std::to_string(id.value_or(0)));
}

void solo(Game& game, std::uint32_t count)
{
    press(game, Action::Solo);
    press(game, Action::TeamSize, count);
    press(game, Action::DraftNext);
    press(game, Action::Begin);
    ASSERT_EQ(game.run().seats(), count);
}

void visit(Game& game, application::NodeId id)
{
    press(game, Action::Route, id.value);
    const auto phase = game.run().state().phase;
    if (phase == application::RunPhase::Battle)
    {
        press(game, Action::Select);
        press(game, Action::Use);
        press(game, Action::Skip);
    }
    else if (phase == application::RunPhase::Shop || phase == application::RunPhase::Story)
    {
        press(game, Action::Choose, 0);
        press(game, Action::ConfirmOption);
    }
    ASSERT_EQ(game.run().state().phase, application::RunPhase::Map);
}

TEST(Equipment, ShopShowsCombinedShortfallAndKeepsBothDraftsAfterConflict)
{
    auto [setup, names] = rules();
    // 固定入口为商店，使用正式 12 金回潮与 10 金队伍补给。玩家起始 15 + 奶蛙加成 5。
    setup.mode.startingGold = 15;
    setup.stage.requirements.clear();
    auto& entrance = setup.nodes.at(1);
    const auto& shop = setup.nodes.at(3);
    entrance = {12, "入口商店", application::NodeKind::Shop, {21, 22}};
    entrance.options = {shop.options.at(1), shop.options.at(3), shop.options.at(0)};
    Game game(std::move(setup), std::move(names));
    ASSERT_NO_FATAL_FAILURE(solo(game, 2));
    press(game, Action::Route, 12);
    ASSERT_EQ(game.run().state().phase, application::RunPhase::Shop);
    press(game, Action::SwitchSeat, 0);
    press(game, Action::Choose, 2);
    EXPECT_TRUE(shows(game, "支付后剩余 8 金"));
    press(game, Action::ConfirmOption);
    press(game, Action::SwitchSeat, 1);
    press(game, Action::Choose, 4);
    EXPECT_TRUE(shows(game, "P1 合计 22 金，余额 20 金，还差 2 金"));
    press(game, Action::ConfirmOption);
    EXPECT_TRUE(game.run().conflict());
    EXPECT_TRUE(shows(game, "还差 2 金"));
    EXPECT_EQ(game.run().balance(0), 20);
    EXPECT_EQ(game.run().state().option, 2U);
    EXPECT_EQ(game.run().state(1).option, 4U);
    press(game, Action::SwitchSeat, 1);
    press(game, Action::Choose, 1);
    EXPECT_TRUE(shows(game, "支付后剩余 2 金"));
    press(game, Action::ConfirmOption);
    press(game, Action::SwitchSeat, 0);
    press(game, Action::ConfirmOption);
    EXPECT_EQ(game.run().state().phase, application::RunPhase::Map);
    EXPECT_EQ(game.run().balance(0), 2);
    EXPECT_EQ(game.run().state().deck.size(), 26U);
    EXPECT_EQ(game.run().state(1).deck.size(), 25U);
}

TEST(Equipment, WeaponShopPreviewsPriceCancelsAndConfirmsOnlyOncePerSeat)
{
    auto [setup, names] = rules();
    Game game(std::move(setup), std::move(names));
    ASSERT_NO_FATAL_FAILURE(solo(game, 1));
    ASSERT_NO_FATAL_FAILURE(visit(game, 12));
    const auto& run = game.run();
    press(game, Action::Route, 22);
    ASSERT_EQ(run.state().phase, application::RunPhase::Shop);
    const auto screen = game.screen();
    const auto entry = std::ranges::find(screen.buttons, Action::GearShop, &Button::action);
    ASSERT_NE(entry, screen.buttons.end());
    for (const auto& b : screen.buttons)
    {
        if (b.action != Action::GearShop)
        {
            const auto& r = entry->rect;
            const auto& other = b.rect;
            EXPECT_TRUE(r.x + r.w <= other.x || r.y + r.h <= other.y || other.x + other.w <= r.x ||
                        other.y + other.h <= r.y);
        }
    }
    press(game, Action::GearShop);
    EXPECT_FALSE(hasAction(game, Action::Choose));
    EXPECT_FALSE(hasAction(game, Action::BuyGear));
    press(game, Action::SelectItem, 2);
    EXPECT_TRUE(shows(game, "购买后剩余 18 金"));
    EXPECT_TRUE(hasAction(game, Action::BuyGear));
    press(game, Action::Close);
    EXPECT_EQ(run.balance(0), 30);
    EXPECT_EQ(run.state().inventory.bag.size(), 1U);
    press(game, Action::GearShop);
    press(game, Action::SelectItem, 2);
    press(game, Action::BuyGear, 2);
    EXPECT_EQ(run.balance(0), 18);
    EXPECT_EQ(run.state().inventory.bag.size(), 2U);
    EXPECT_EQ(run.attackBonus(0), 0);
    press(game, Action::GearShop);
    EXPECT_TRUE(shows(game, "已在本店购买"));
    EXPECT_FALSE(hasAction(game, Action::BuyGear));
    press(game, Action::Close);
    press(game, Action::Choose, 0);
    press(game, Action::ConfirmOption);
    ASSERT_EQ(run.state().phase, application::RunPhase::Map);
    ASSERT_EQ(run.state().inventory.bag.size(), 2U);
    const auto id = run.state().inventory.bag.back();
    press(game, Action::Inventory);
    press(game, Action::SelectItem, id);
    press(game, Action::Equip, id);
    EXPECT_EQ(run.attackBonus(0), 4);
}

TEST(Equipment, SelectingAnotherCharacterRemovesOnlyTheChosenInstanceFromOneSharedWallet)
{
    auto [setup, names] = rules();
    Game game(std::move(setup), std::move(names));
    ASSERT_NO_FATAL_FAILURE(solo(game, 2));
    const auto& run = game.run();
    ASSERT_EQ(run.balance(0), 25);
    const auto original = run.state().deck;
    const auto id = run.state(1).deck[6].id;
    press(game, Action::RemoveCard);
    press(game, Action::SelectOwner, 1);
    press(game, Action::Next);
    press(game, Action::SelectItem, static_cast<std::uint32_t>(id));
    EXPECT_TRUE(shows(game, "剩余 24 张"));
    EXPECT_EQ(run.balance(1), 25);
    press(game, Action::Close);
    EXPECT_EQ(run.state(1).deck.size(), 25U);
    press(game, Action::RemoveCard);
    press(game, Action::Next);
    press(game, Action::SelectItem, static_cast<std::uint32_t>(id));
    press(game, Action::ConfirmRemoval, static_cast<std::uint32_t>(id));
    EXPECT_EQ(run.balance(0), 13);
    EXPECT_EQ(run.balance(1), 13);
    EXPECT_EQ(run.state(0).deck, original);
    EXPECT_EQ(run.state(1).deck.size(), 24U);
    ASSERT_EQ(run.state(1).inventory.removed.size(), 1U);
    EXPECT_EQ(run.state(1).inventory.removed.front(), id);
}

TEST(Equipment, PreviewDoesNotEquipUntilConfirmationAndUnequipReturnsTheSameWeapon)
{
    auto [setup, names] = rules();
    Game game(std::move(setup), std::move(names));
    ASSERT_NO_FATAL_FAILURE(solo(game, 1));
    ASSERT_NO_FATAL_FAILURE(visit(game, 11));
    const auto& run = game.run();
    ASSERT_EQ(run.state().inventory.bag.size(), 1U);
    const auto id = run.state().inventory.bag.front();
    press(game, Action::Inventory);
    EXPECT_TRUE(shows(game, "未装备"));
    press(game, Action::SelectItem, id);
    EXPECT_TRUE(shows(game, "换装后额外伤害"));
    EXPECT_EQ(run.attackBonus(0), 0);
    press(game, Action::Equip, id);
    EXPECT_EQ(run.attackBonus(0), application::gear(id)->damage);
    EXPECT_TRUE(run.state().inventory.bag.empty());
    press(game, Action::Inventory);
    press(game, Action::Equip, 0);
    EXPECT_EQ(run.attackBonus(0), 0);
    ASSERT_EQ(run.state().inventory.bag.size(), 1U);
    EXPECT_EQ(run.state().inventory.bag.front(), id);
}

TEST(Equipment, TreasureListRevealsHolderAndScopeOnlyAfterSelectingAnIcon)
{
    auto [setup, names] = rules();
    Game game(std::move(setup), std::move(names));
    ASSERT_NO_FATAL_FAILURE(solo(game, 1));
    for (int step = 0; step < 5; ++step)
    {
        const auto& choices = game.run().state().choices;
        ASSERT_FALSE(choices.empty());
        ASSERT_NO_FATAL_FAILURE(visit(game, choices.front()));
    }
    const auto& items = game.run().state().inventory.treasures;
    ASSERT_EQ(items.size(), 1U);
    const auto id = items.front();
    const auto* treasure = application::treasure(id);
    ASSERT_NE(treasure, nullptr);
    press(game, Action::Treasures);
    EXPECT_FALSE(shows(game, treasure->name));
    EXPECT_FALSE(shows(game, "生效范围"));
    EXPECT_FALSE(hasAction(game, Action::Equip));
    press(game, Action::SelectItem, id);
    EXPECT_TRUE(shows(game, treasure->name));
    EXPECT_TRUE(shows(game, "持有者"));
    EXPECT_TRUE(shows(game, "生效范围"));
    EXPECT_FALSE(hasAction(game, Action::Equip));
    press(game, Action::Close);
    EXPECT_EQ(items.size(), 1U);
}
} // namespace
} // namespace milk::viewmodel

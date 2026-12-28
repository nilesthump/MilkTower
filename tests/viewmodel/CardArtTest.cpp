#include "Package.hpp"
#include "milk/viewmodel/Game.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace milk::viewmodel
{
namespace
{
game::Content shipped()
{
    return game::loadBundle(game::bundle(MILK_CONTENT_DIR), std::filesystem::temp_directory_path())
        .value();
}

void tap(Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    const auto screen = game.screen();
    for (const auto& button : screen.buttons)
    {
        if (button.action == action && (!id || button.id == *id))
        {
            const auto& r = button.rect;
            game.tap(r.x + r.w / 2, r.y + r.h / 2);
            return;
        }
    }
    throw std::logic_error("当前画面缺少测试入口");
}

bool includes(const std::vector<Item>& items, std::string_view phrase)
{
    return std::ranges::any_of(items,
                               [&](const auto& item)
                               {
                                   return item.kind == Kind::Text &&
                                          item.value.find(phrase) != std::string::npos;
                               });
}

TEST(CardArt, SelectingEachHeroShowsItsDeckStyleAndMatchingHandIllustrations)
{
    const auto [setup, names] = shipped();
    ASSERT_EQ(setup.loadouts.size(), kHeroes.size());
    std::set<std::uint32_t> tints;
    for (std::size_t i = 0; i < kHeroes.size(); ++i)
    {
        Game game(setup, names);
        tap(game, Action::ChooseHero, static_cast<std::uint32_t>(i));
        const auto map = game.screen();
        const auto& deck = setup.loadouts[i];
        ASSERT_TRUE(includes(map.items, deck.name));
        EXPECT_TRUE(includes(map.items, deck.style));
        EXPECT_EQ(game.run().state().deck.size(), deck.deck.size());

        tap(game, Action::Route, 11);
        const auto screen = game.screen();
        ASSERT_FALSE(screen.hand.empty());
        const auto& instances = game.run().battleState()->characters.front().hand;
        for (const auto& card : screen.hand)
        {
            const auto instance =
                std::ranges::find(instances, battle::CardId{card.id}, &battle::BattleCard::id);
            ASSERT_NE(instance, instances.end());
            const auto id = instance->definition;
            const auto key = "card." + std::to_string(static_cast<std::uint32_t>(id));
            const auto art = std::ranges::find(card.face, key, &Item::value);
            ASSERT_NE(art, card.face.end());
            EXPECT_EQ(art->kind, Kind::Sprite);
            EXPECT_EQ(art->rect.w, art->rect.h * 2);
            const auto label = std::ranges::find(card.face, names.at(id), &Item::value);
            ASSERT_NE(label, card.face.end());
            tints.insert(label->rgb);
        }
    }
    EXPECT_EQ(tints.size(), kHeroes.size());
}

TEST(CardArt, InspectingConditionalStepsShowsTheirPhaseAndReferencedResult)
{
    auto [setup, names] = shipped();
    setup.loadouts[0].deck.assign(5, battle::DefinitionId{422});
    Game game(setup, names);
    tap(game, Action::Deck);
    const auto pile = game.screen();
    EXPECT_TRUE(includes(pile.items, "抽到牌后"));
    tap(game, Action::InspectPile, 422);
    const auto info = game.screen();
    EXPECT_TRUE(includes(info.items, "1  即时"));
    EXPECT_TRUE(includes(info.items, "2  结算"));
    EXPECT_TRUE(includes(info.items, "3  结算"));
    EXPECT_TRUE(includes(info.items, "第 1 步抽到牌后"));
    const auto art = std::ranges::find(info.items, "card.422", &Item::value);
    ASSERT_NE(art, info.items.end());
    EXPECT_EQ(art->rect.w, 480);
    tap(game, Action::Close);
    EXPECT_TRUE(includes(game.screen().items, "点击卡牌查看详情"));
}

TEST(CardArt, UnknownArtKeepsGenericIconAndLateStepsStayDeferredAcrossPages)
{
    auto [setup, names] = shipped();
    const battle::DefinitionId extra{900};
    battle::CardDefinition card{extra, 1, {battle::Attack{1}}};
    card.steps.resize(6, battle::Shield{1});
    setup.cards.push_back(card);
    setup.loadouts[0].deck.assign(5, extra);
    names.emplace(extra, "长序列");
    Game game(setup, names);
    tap(game, Action::Deck);
    tap(game, Action::InspectPile, 900);
    tap(game, Action::Next);
    const auto page = game.screen();
    EXPECT_TRUE(includes(page.items, "6  结算"));
    EXPECT_TRUE(includes(page.items, "抵挡 1 次伤害"));
    const auto generic = std::ranges::find(page.items, "sword", &Item::value);
    const auto art = std::ranges::find(page.items, "card.900", &Item::value);
    ASSERT_NE(generic, page.items.end());
    ASSERT_NE(art, page.items.end());
    EXPECT_LT(generic, art);
}
} // namespace
} // namespace milk::viewmodel

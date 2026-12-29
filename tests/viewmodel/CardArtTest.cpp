#include "Package.hpp"
#include "milk/core/Battle.hpp"
#include "milk/viewmodel/Game.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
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
    throw std::logic_error("当前画面缺少测试入口 " + std::to_string(static_cast<int>(action)));
}

void draft(Game& game, std::uint32_t avatar = 0)
{
    tap(game, Action::Solo);
    tap(game, Action::DraftNext);
    tap(game, Action::ChooseHero, avatar);
}

void openDeck(Game& game)
{
    draft(game);
    tap(game, Action::Begin);
    tap(game, Action::Deck);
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
        draft(game, static_cast<std::uint32_t>(i));
        const auto preview = game.screen();
        const auto& deck = setup.loadouts[i];
        ASSERT_TRUE(includes(preview.items, deck.name));
        EXPECT_TRUE(includes(preview.items, deck.style));
        tap(game, Action::Begin);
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
    setup.loadouts[0].deck.assign(25, battle::DefinitionId{422});
    Game game(setup, names);
    openDeck(game);
    const auto pile = game.screen();
    EXPECT_TRUE(includes(pile.items, "抽到牌后"));
    tap(game, Action::InspectPile, 422);
    const auto info = game.screen();
    EXPECT_TRUE(includes(info.items, "即时"));
    EXPECT_TRUE(includes(info.items, "结算"));
    EXPECT_TRUE(includes(info.items, "抽到牌后"));
    EXPECT_TRUE(includes(info.items, "消耗 1 点能量"));
    EXPECT_FALSE(includes(info.items, "第 1 步"));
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
    setup.loadouts[0].deck.assign(25, extra);
    names.emplace(extra, "长序列");
    Game game(setup, names);
    openDeck(game);
    tap(game, Action::InspectPile, 900);
    tap(game, Action::Next);
    const auto page = game.screen();
    EXPECT_TRUE(includes(page.items, "结算"));
    EXPECT_TRUE(includes(page.items, "抵挡一次伤害"));
    const auto generic = std::ranges::find(page.items, "sword", &Item::value);
    const auto art = std::ranges::find(page.items, "card.900", &Item::value);
    ASSERT_NE(generic, page.items.end());
    ASSERT_NE(art, page.items.end());
    EXPECT_LT(generic, art);
}
TEST(CardArt, AllShippedCardsMatchTheSiteByTimingAndSentence)
{
    auto [setup, names] = shipped();
    std::ifstream sample(std::filesystem::path(MILK_CONTENT_DIR).parent_path() /
                         "site/card-sentences.txt");
    ASSERT_TRUE(sample);
    std::map<std::uint32_t, std::vector<std::string>> sentences;
    std::string line;
    while (std::getline(sample, line))
    {
        const auto split = line.find('|');
        ASSERT_NE(split, std::string::npos);
        sentences[static_cast<std::uint32_t>(std::stoul(line.substr(0, split)))].push_back(
            line.substr(split + 1));
    }
    ASSERT_EQ(sentences.size(), setup.cards.size());
    for (const auto& card : setup.cards)
    {
        const auto id = static_cast<std::uint32_t>(card.id);
        SCOPED_TRACE(id);
        setup.loadouts[0].deck.assign(25, card.id);
        Game game(setup, names);
        openDeck(game);
        tap(game, Action::InspectPile, id);
        const auto info = game.screen();
        std::vector<std::string> actual;
        for (std::size_t i = 0; i + 1 < info.items.size(); ++i)
        {
            const auto& item = info.items[i];
            if (item.kind == Kind::Text && (item.value == "即时" || item.value == "结算"))
            {
                actual.push_back(item.value + "|" + info.items[i + 1].value);
            }
        }
        EXPECT_EQ(actual, sentences.at(id));
        EXPECT_FALSE(includes(info.items, "费"));
    }
}

TEST(CardArt, FrogCardsUseActualDamageAndOnlySuccessfulRestoration)
{
    using namespace battle;
    const auto [setup, names] = shipped();
    const auto play = [&](unsigned card, int health, int shields, int defense)
    {
        Character frog{CharacterId{1}};
        frog.body.health = health;
        frog.hand = {{CardId{1}, DefinitionId{card}}};
        frog.drawPile = {{CardId{2}, DefinitionId{401}}};
        Enemy enemy{EnemyId{1}};
        enemy.body.shields = shields;
        enemy.body.defense = defense;
        auto battle = std::get<Battle>(Battle::create({setup.cards, {frog}, {enemy}}));
        EXPECT_EQ(battle.submit(Play{frog.id, CardId{1}, enemy.id}).error, Error::None);
        return battle.state();
    };
    const auto bubble = play(402, 20, 0, 0);
    EXPECT_EQ(bubble.enemies.front().body.health, 8);
    EXPECT_EQ(bubble.characters.front().energy, 1);
    const auto blocked = play(402, 20, 3, 0);
    EXPECT_EQ(blocked.enemies.front().body.health, 20);
    EXPECT_EQ(blocked.characters.front().energy, 0);
    const auto healed = play(404, 10, 0, 3);
    EXPECT_EQ(healed.enemies.front().body.health, 14);
    EXPECT_EQ(healed.characters.front().body.health, 16);
    EXPECT_EQ(healed.characters.front().hand.size(), 1U);
    const auto full = play(404, 20, 0, 3);
    EXPECT_TRUE(full.characters.front().hand.empty());
    EXPECT_EQ(full.characters.front().drawPile.size(), 1U);
}

TEST(CardArt, DragAndClickSubmitTheSameCardOnceWithOrWithoutATarget)
{
    auto [setup, names] = shipped();
    for (const auto id : {201U, 402U, 403U, 422U})
    {
        SCOPED_TRACE(id);
        setup.loadouts[0].deck.assign(25, battle::DefinitionId{id});
        Game drag(setup, names);
        Game click(setup, names);
        for (auto* game : {&drag, &click})
        {
            draft(*game);
            tap(*game, Action::Begin);
            tap(*game, Action::Route, 11);
        }
        const auto screen = drag.screen();
        ASSERT_FALSE(screen.hand.empty());
        ASSERT_FALSE(screen.dropTargets.empty());
        const auto instance = screen.hand.back().id;
        const bool targeted = id == 402 || id == 422;
        ASSERT_EQ(screen.hand.back().needsTarget, targeted);
        const auto target = screen.dropTargets.front().id;
        const auto initial = *drag.run().battleState();
        drag.drop(instance, targeted ? 0 : target);
        drag.drop(instance, 9999);
        drag.drop(9999, target);
        EXPECT_EQ(*drag.run().battleState(), initial);
        tap(click, Action::Select, instance);
        tap(click, targeted ? Action::Target : Action::Use, targeted ? target : 0);
        drag.drop(instance, targeted ? target : 0);
        EXPECT_NE(*drag.run().battleState(), initial);
        EXPECT_EQ(*drag.run().battleState(), *click.run().battleState());
        drag.drop(instance, targeted ? target : 0);
        EXPECT_EQ(*drag.run().battleState(), *click.run().battleState());
    }
}

TEST(CardArt, SingleCardCanBeDraggedOnlyAfterTheOverlayCloses)
{
    auto [setup, names] = shipped();
    setup.handSize = 1;
    setup.loadouts[0].deck.assign(25, battle::DefinitionId{402});
    Game game(setup, names);
    draft(game);
    tap(game, Action::Begin);
    tap(game, Action::Route, 11);
    const auto screen = game.screen();
    ASSERT_EQ(screen.hand.size(), 1U);
    ASSERT_FALSE(screen.dropTargets.empty());
    const auto id = screen.hand.front().id;
    const auto target = screen.dropTargets.front().id;
    const auto initial = *game.run().battleState();
    tap(game, Action::Deck);
    game.drop(id, target);
    EXPECT_EQ(*game.run().battleState(), initial);
    tap(game, Action::Close);
    game.drop(id, target);
    EXPECT_NE(*game.run().battleState(), initial);
}

TEST(CardArt, SpeciesDeterminesFlightAndGroundAnchorsRegardlessOfSlot)
{
    auto [setup, names] = shipped();
    ASSERT_FALSE(setup.world.mushrooms.empty());
    ASSERT_FALSE(setup.world.bats.empty());
    // 刻意将飞行单位换到前排、地面单位换到后排。
    setup.world.mushrooms.front() = battle::Species::Moth;
    setup.world.bats.front() = battle::Species::Lantern;
    Game game(setup, names);
    draft(game);
    tap(game, Action::Begin);
    tap(game, Action::Route, 11);
    const auto screen = game.screen();
    EXPECT_TRUE(includes(screen.items, "蓄力"));
    EXPECT_TRUE(includes(screen.items, "为同伴加"));
    for (const auto* key : {"frog", "lantern", "moth"})
    {
        const auto body = std::ranges::find(screen.items, key, &Item::value);
        ASSERT_NE(body, screen.items.end()) << key;
        EXPECT_EQ(body->part, ActorPart::Body);
        EXPECT_EQ(body->hover > 0, body->value == "moth");
        const auto shadow = std::ranges::find_if(screen.items,
                                                 [&](const auto& item)
                                                 {
                                                     return item.actor == body->actor &&
                                                            item.part == ActorPart::Shadow;
                                                 });
        ASSERT_NE(shadow, screen.items.end());
        EXPECT_EQ(shadow->rect.y + 10, body->rect.y + body->rect.h + body->hover);
    }
}
} // namespace
} // namespace milk::viewmodel

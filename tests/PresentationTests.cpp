#include "milk/presentation/ClientPlan.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace milk::presentation
{
namespace
{
using viewmodel::Action;
using viewmodel::Beat;
using viewmodel::Impact;
using viewmodel::Screen;

std::string source()
{
    std::ifstream input(std::string(MILK_SOURCE_DIR) + "/assets/ui/client.json");
    return std::string(std::istreambuf_iterator<char>(input), {});
}

ClientPlan profile(const char* platform = "desktop")
{
    auto result = parseClientPlan(source(), platform);
    if (const auto* error = std::get_if<std::string>(&result))
    {
        throw std::runtime_error(*error);
    }
    return std::get<ClientPlan>(result);
}

std::string replace(std::string from, std::string to)
{
    auto json = source();
    return json.replace(json.find(from), from.size(), to);
}

TEST(ClientPlan, ShipsTwoLayoutsWithOneVisualMapping)
{
    const auto desktop = profile();
    const auto android = profile("android");
    EXPECT_GT(desktop.layout.budget, android.layout.budget);
    EXPECT_EQ(android.pictures.at("cap").file, desktop.pictures.at("cap").file);
    EXPECT_EQ(android.pictures.at("cap").region->x, 382);
    EXPECT_TRUE(desktop.pictures.at("frog").flip);
    EXPECT_FALSE(desktop.pictures.at("dog").flip);
    ASSERT_EQ(desktop.audio.size(), 13U);
    EXPECT_EQ(desktop.audio, android.audio);
    for (const auto& [key, file] : desktop.audio)
    {
        std::ifstream stream(std::string(MILK_SOURCE_DIR) + "/assets/" + file, std::ios::binary);
        ASSERT_TRUE(stream) << key;
        std::string header(4, ' ');
        stream.read(header.data(), 4);
        EXPECT_EQ(header, file.ends_with(".ogg") ? "OggS" : "RIFF") << key;
    }
    EXPECT_EQ(android.translate("出牌"), "出牌");
    EXPECT_EQ(desktop.toolbar.size(), 2U);
    const auto remapped =
        parseClientPlan(replace("\"captions\": {}", "\"captions\": {\"加速\":\"Fast\"}"),
                        "desktop");
    EXPECT_EQ(std::get<ClientPlan>(remapped).translate("加速"), "Fast");
}

TEST(ClientPlan, SwitchesThemesAtBattleBoundariesAndPicksOneSoundPerImpactBatch)
{
    using viewmodel::Ambience;
    EXPECT_EQ(themeFor(Ambience::Map), "map");
    EXPECT_EQ(themeFor(Ambience::Boss), "boss");
    EXPECT_EQ(themeFor(Ambience::Battle), "battle");
    EXPECT_EQ(themeFor(Ambience::Reward), "map");
    EXPECT_EQ(themeFor(Ambience::Victory), "map");
    EXPECT_EQ(themeFor(Ambience::Defeat), "map");
    Beat beat{0, {}};
    EXPECT_EQ(impactCue(beat), "cast");
    beat.impacts.push_back({1, 0, true, false, false, 4, 10});
    EXPECT_EQ(impactCue(beat), "block");
    beat.impacts.push_back({2, 1, false, false, false, 3, 10});
    EXPECT_EQ(impactCue(beat), "hit");
    beat.impacts.back().died = true;
    EXPECT_EQ(impactCue(beat), "fall");
}

TEST(ClientPlan, RejectsInvalidOrUnregisteredBindingsAndAssets)
{
    for (const auto& json :
         std::vector<std::string>{"{",
                                  replace("\"skip\"", "\"use\""),
                                  replace("\"speed\"", "\"skip\""),
                                  replace("art/Valley.png", "art/../Valley.png"),
                                  replace("audio/map.ogg", "audio/../map.ogg"),
                                  replace("audio/hit.wav", "audio/hit.ogg"),
                                  replace("audio/boss.ogg", "audio/boss.wav"),
                                  replace("\"strike\":", "\"unknown\":"),
                                  replace("\"flight\": 0.27", "\"flight\": 0"),
                                  replace("1090, 630", "1400, 630"),
                                  replace("\"scope\": \"run\"", "\"scope\": \"network\""),
                                  replace("\"arena\":", "\"unknown\":")})
    {
        EXPECT_TRUE(std::holds_alternative<std::string>(parseClientPlan(json, "desktop")));
    }
    EXPECT_TRUE(std::holds_alternative<std::string>(parseClientPlan(source(), "unknown")));
}

TEST(ClientPlan, InputAndDrawingShareBoundsAcrossProfiles)
{
    const auto android = profile("android");
    const auto v = fitViewport(android.layout, {30, 0, 1200, 688}, 2.08f);
    EXPECT_NEAR(v.world.scale * 2.08f, 2.f, 0.001f);
    EXPECT_LT(v.overlay.scale, v.page.scale);
    const auto p = v.page.project({747.5f, 659.5f});
    Screen screen;
    screen.buttons.push_back({{651, 611, 189, 92}, Action::ChooseHero, 2});
    auto local = mapTap(v, screen, p);
    ASSERT_TRUE(local);
    EXPECT_NEAR(local->x, 747.5f, .001f);
    EXPECT_NEAR(local->y, 659.5f, .001f);
    screen.overlayStart = 0;
    screen.items.push_back({viewmodel::Kind::Box, {0, 0, 1280, 720}, 0});
    local = mapTap(v, screen, v.overlay.project({638.5f, 628.5f}));
    ASSERT_TRUE(local);
    EXPECT_NEAR(local->x, 638.5f, .001f);
    EXPECT_NEAR(local->y, 628.5f, .001f);
    const auto desktop = fitViewport(profile().layout, {0, 0, 1280, 720}, 1.5f);
    EXPECT_FLOAT_EQ(desktop.page.scale, 1.f);
    EXPECT_FLOAT_EQ(desktop.world.scale, 1.f);
}

TEST(ClientPlan, TargetUsesWorldTransformAndIgnoresMargin)
{
    Screen screen;
    screen.buttons.push_back({{900, 120, 172, 200}, Action::Target, 91});
    const auto viewport = fitViewport(profile().layout, {120, 0, 1040, 720}, 1.f);
    const auto world = mapTap(viewport, screen, {1071, 319});
    ASSERT_TRUE(world);
    EXPECT_TRUE(
        screen.buttons.front().contains(static_cast<int>(world->x), static_cast<int>(world->y)));
    const auto margin = viewport.page.project({905, 170});
    ASSERT_LT(margin.x, 900.f);
    EXPECT_FALSE(mapTap(viewport, screen, margin));
}

TEST(ClientPlan, PlaybackAllowsInspectionButNeverResubmitsOldAttacks)
{
    const auto plan = profile();
    Screen latest;
    latest.buttons.push_back({{1007, 11, 119, 50}, Action::Deck});
    latest.buttons.push_back({{705, 120, 216, 251}, Action::Target, 5});
    latest.buttons.push_back({{580, 450, 140, 151}, Action::Select, 14});
    EXPECT_EQ(playbackInput(plan, latest, 1020, 25), Interaction::Inspect);
    EXPECT_EQ(playbackInput(plan, latest, 850, 200), Interaction::Ignore);
    EXPECT_EQ(playbackInput(plan, latest, 640, 536), Interaction::Ignore);
    EXPECT_EQ(playbackInput(plan, latest, 1176, 659), Interaction::Skip);
    EXPECT_EQ(playbackInput(plan, latest, 103, 659), Interaction::Speed);
    EXPECT_EQ(playbackInput(plan, latest, 1264, 659), Interaction::Ignore);
}

TEST(ClientPlan, SavingTheBattleResultDoesNotInterruptTheFinalHit)
{
    using viewmodel::Ambience;
    Screen latest;
    for (const auto result : {Ambience::Reward, Ambience::Victory, Ambience::Defeat})
    {
        latest.ambience = result;
        EXPECT_FALSE(discardPlayback(1, result, latest));
        EXPECT_FALSE(discardPlayback(4, result, latest));
        EXPECT_TRUE(discardPlayback(5, result, latest));
        EXPECT_TRUE(discardPlayback(1, Ambience::Battle, latest));
    }
    latest.ambience = Ambience::Map;
    EXPECT_TRUE(discardPlayback(1, Ambience::Victory, latest));
    latest.battle = true;
    latest.ambience = Ambience::Boss;
    EXPECT_FALSE(discardPlayback(1, Ambience::Boss, latest));
}

TEST(ClientPlan, BatchStrikesRunTogetherAndDeathBlocksTheNextAction)
{
    const auto timing = profile().timing;
    const Impact first{1, 2, false, false, false, 18, 20};
    const Impact peer{2, 0, true, false, false, 16, 16};
    const Impact death{1, 18, false, true, false, 0, 20};
    const Impact revive{1, 0, false, false, true, 8, 20};
    std::vector<Beat> beats{{0, {first, peer}}, {0, {death}}, {0, {revive}}, {3, {peer}}};
    const auto graph = sequence(beats, timing);
    ASSERT_EQ(graph.size(), 4U);
    EXPECT_FALSE(graph.front().after);
    EXPECT_EQ(graph[1].after, 0U);
    EXPECT_EQ(graph[1].strike, 1);
    EXPECT_GT(graph[1].start, graph[0].hit);
    EXPECT_LT(graph[1].start, graph[0].finish);
    EXPECT_GE(graph[2].start, graph[1].hit + timing.fall);
    EXPECT_EQ(graph[2].strike, 0);
    EXPECT_FLOAT_EQ(graph[3].start, graph[2].finish);
    EXPECT_TRUE(sequence({}, timing).empty());
}

TEST(ClientPlan, MergesPendingRequestsAndIgnoresLateReleases)
{
    Residency assets;
    ASSERT_EQ(assets.replace(Scope::Run, {"frog"}).size(), 1U);
    EXPECT_TRUE(assets.replace(Scope::Effect, {"frog"}).empty());
    EXPECT_FALSE(assets.settled());
    EXPECT_TRUE(assets.replace(Scope::Run, {}).empty());
    EXPECT_FALSE(assets.settled());
    EXPECT_TRUE(assets.replace(Scope::Effect, {}).empty());
    EXPECT_TRUE(assets.settled());
    assets.complete("frog", 25);
    EXPECT_TRUE(assets.available("frog"));
    EXPECT_TRUE(assets.trim(1, {"frog"}).empty());
    EXPECT_EQ(assets.trim(1), std::vector<std::string>{"frog"});
    assets.complete("frog", 25);
    EXPECT_FALSE(assets.available("frog"));
}

TEST(ClientPlan, EvictsOldestInactiveOnlyAndHandlesDecodeFailure)
{
    Residency assets;
    EXPECT_EQ(assets.replace(Scope::Chapter, {"tower"}).size(), 1U);
    assets.complete("tower", 10);
    EXPECT_EQ(assets.replace(Scope::Chapter, {"hill"}).size(), 1U);
    assets.complete("hill", 12);
    EXPECT_EQ(assets.replace(Scope::Chapter, {"lava"}).size(), 1U);
    assets.complete("lava", 13);
    EXPECT_EQ(assets.trim(25), std::vector<std::string>{"tower"});
    EXPECT_EQ(assets.trim(0), std::vector<std::string>{"hill"});
    EXPECT_TRUE(assets.available("lava"));
    EXPECT_EQ(assets.replace(Scope::Run, {"missing"}).size(), 1U);
    assets.complete("missing", 0);
    EXPECT_TRUE(assets.settled());
    EXPECT_FALSE(assets.available("missing"));
}

TEST(ClientPlan, CardIllustrationsStayInsideTheirOwnAtlasCells)
{
    const auto plan = profile();
    for (const bool hero : {false, true})
    {
        const auto path = hero ? "art/HeroCards.png" : "art/CoreCards.png";
        std::ifstream atlas(std::string(MILK_SOURCE_DIR) + "/assets/" + path, std::ios::binary);
        // PNG 的 IHDR 中，宽度与高度各占四个大端字节。
        atlas.seekg(16);
        const auto dimension = [&]
        {
            std::uint32_t value = 0;
            for (int i = 0; i < 4; ++i)
            {
                value = value * 256 + static_cast<unsigned char>(atlas.get());
            }
            return static_cast<int>(value);
        };
        const int width = dimension();
        const int height = dimension();
        ASSERT_TRUE(atlas.good());
        const int cells = hero ? 5 : 3;
        for (int row = 0; row < cells; ++row)
        {
            for (int col = 0; col < cells; ++col)
            {
                const int id = (hero ? 401 + 10 * row : 1 + 100 * row) + col;
                const auto& art = plan.pictures.at("card." + std::to_string(id));
                EXPECT_EQ(art.file, path);
                ASSERT_TRUE(art.region);
                const auto rect = *art.region;
                EXPECT_EQ(rect.w, 2 * rect.h);
                EXPECT_GT(rect.x, width * col / cells);
                EXPECT_GT(rect.y, height * row / cells);
                EXPECT_LT(rect.x + rect.w, width * (col + 1) / cells);
                EXPECT_LT(rect.y + rect.h, height * (row + 1) / cells);
            }
        }
    }
}
TEST(ClientPlan, EveryActorHasAPixelContactRowAndInvalidHeightsAreRejected)
{
    const auto plan = profile();
    for (const auto* name : {"frog",
                             "dog",
                             "egg",
                             "mouse",
                             "chicken",
                             "cap",
                             "bat",
                             "king",
                             "beetle",
                             "moth",
                             "lantern"})
    {
        const auto& picture = plan.pictures.at(name);
        EXPECT_GT(picture.contactY, 0.9f);
        EXPECT_LT(picture.contactY, 1.0f);
        EXPECT_TRUE(std::ifstream(std::string(MILK_SOURCE_DIR) + "/assets/" + picture.file))
            << name;
    }
    EXPECT_TRUE(
        std::holds_alternative<std::string>(parseClientPlan(replace("0.98779", "1.2"), "desktop")));
}

TEST(ClientPlan, FirstMotionSeparatesTapSlideCastAndCancellation)
{
    EXPECT_EQ(classifyHand({4, -3}, 8, true, true), HandGesture::Pending);
    EXPECT_EQ(classifyHand({-22, -7}, 8, true, true), HandGesture::Slide);
    EXPECT_EQ(classifyHand({10, -25}, 8, true, true), HandGesture::Play);
    EXPECT_EQ(classifyHand({0, -25}, 8, true, false), HandGesture::Play);
    EXPECT_EQ(classifyHand({16, 0}, 8, true, false), HandGesture::Cancel);
    EXPECT_EQ(classifyHand({0, -25}, 8, false, true), HandGesture::Cancel);
    EXPECT_EQ(classifyHand({0, 25}, 8, true, true), HandGesture::Cancel);
}

TEST(ClientPlan, DropsResolveInBattleCoordinatesAndCancelOverHandOrOverlay)
{
    for (const auto* name : {"android", "desktop"})
    {
        const auto v = fitViewport(profile(name).layout, {38, 17, 1152, 650}, 2);
        Screen s;
        s.battle = true;
        s.hand.push_back({1, 0, false, {}, true, true});
        s.hand.push_back({2, 1, false, {}, false, true});
        s.dropTargets.push_back({{800, 100, 140, 160}, Action::Target, 9});
        const auto target = v.world.project({870, 180});
        const auto space = v.world.project({600, 200});
        EXPECT_EQ(dropTarget(v, s, 1, target), 9U);
        EXPECT_FALSE(dropTarget(v, s, 1, space));
        EXPECT_FALSE(dropTarget(v, s, 99, target));
        EXPECT_EQ(dropTarget(v, s, 2, space), 0U);
        EXPECT_FALSE(dropTarget(v, s, 2, v.page.project({600, 535})));
        s.overlayStart = 0;
        s.items.push_back({});
        EXPECT_FALSE(dropTarget(v, s, 1, target));
    }
}
} // namespace
} // namespace milk::presentation

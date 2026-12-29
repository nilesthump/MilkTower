#include "TowerFile.hpp"

#include "milk/application/Archive.hpp"
#include "milk/application/Economy.hpp"
#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
using Tower = milk::application::Run;
using namespace milk::battle;
constexpr std::array<std::uint64_t, 8> kSeeds{1, 7, 31, 73, 137, 521, 2026, 4096};

RunSetup loadCampaign()
{
    const std::filesystem::path root{MILK_CONTENT_DIR};
    content::CatalogLoader loader;
    if (loader.reload(root / "cards"))
    {
        throw std::runtime_error("无法读取正式卡牌");
    }
    auto loaded = game::loadTower(root / "tower.json", *loader.current());
    if (const auto* error = std::get_if<std::string>(&loaded))
    {
        throw std::runtime_error(*error);
    }
    return std::get<RunSetup>(std::move(loaded));
}

// 不读取抽牌堆和随机流。按战位和手牌顺序出第一张可用牌，指向首个存活敌人。
Command playNext(const BattleState& state, const std::vector<CardDefinition>& cards)
{
    if (state.phase == Phase::Grace)
    {
        return Expire{state.window};
    }
    if (state.phase == Phase::EnemyTurn)
    {
        return AdvanceEnemy{};
    }
    for (const auto& actor : state.characters)
    {
        if (!actor.body.health || actor.hasEnded || actor.hasSkipped ||
            std::ranges::find(state.pending, actor.id, &PendingAction::source) !=
                state.pending.end())
        {
            continue;
        }
        for (const auto& card : actor.hand)
        {
            const auto def = std::ranges::find(cards, card.definition, &CardDefinition::id);
            if (def == cards.end() || def->cost > actor.energy)
            {
                continue;
            }
            Play play{actor.id, card.id};
            if (std::ranges::any_of(def->steps,
                                    [](const Step& step)
                                    {
                                        const auto* attack = std::get_if<Attack>(&step);
                                        return attack && attack->target == Target::Selected;
                                    }))
            {
                const auto enemy = std::ranges::find_if(state.enemies,
                                                        [](const Enemy& e)
                                                        {
                                                            return e.body.health > 0;
                                                        });
                if (enemy == state.enemies.end())
                {
                    break;
                }
                play.target = enemy->id;
            }
            return play;
        }
    }
    throw std::runtime_error("战斗在无合法出牌时停留在选择阶段");
}

// 实际进图和揭示遭遇。沿途不选牌、不购物、不穿装备，测量前统一补满生命。
BattleState opening(const RunSetup& setup, NodeId target)
{
    auto run = std::get<Tower>(Tower::create(setup));
    for (int step = 0; step < 500; ++step)
    {
        if (run.state().phase == RunPhase::Map)
        {
            const auto& choices = run.state().choices;
            auto next = std::ranges::find(choices, target);
            if (next == choices.end())
            {
                next = std::ranges::find_if(choices,
                                            [&](NodeId id)
                                            {
                                                return run.findNode(id)->kind != NodeKind::Battle;
                                            });
            }
            if (choices.empty() || !run.vote(0, next == choices.end() ? choices.front() : *next))
            {
                break;
            }
        }
        else if (run.state().phase == RunPhase::Battle)
        {
            if (run.state().path.back() == target)
            {
                return *run.battleState();
            }
            const auto result = run.submit(playNext(*run.battleState(), setup.cards));
            if (!result.accepted || result.error != Error::None)
            {
                break;
            }
        }
        else if (run.state().phase == RunPhase::Reward)
        {
            for (std::size_t seat = 0; seat < run.seats(); ++seat)
            {
                if (!run.reward(seat, std::nullopt))
                {
                    throw std::runtime_error("无法跳过奖励");
                }
            }
        }
        else if (run.state().phase == RunPhase::Story || run.state().phase == RunPhase::Shop)
        {
            for (std::size_t seat = 0; seat < run.seats() && run.state().phase != RunPhase::Map;
                 ++seat)
            {
                if (!run.choose(seat, 0) || !run.confirm(seat))
                {
                    throw std::runtime_error("无法跳过剧情或购物");
                }
            }
        }
        else
        {
            break;
        }
    }
    throw std::runtime_error("未抵达待测遭遇");
}

struct Totals
{
    unsigned wins = 0;
    std::uint64_t turns = 0;
    int damage = 0;
};

enum class Treasures
{
    None,
    Amber,
    Both
};

void measure(const RunSetup& setup,
             BattleState state,
             std::uint32_t weapon,
             Treasures items,
             Totals& results)
{
    for (auto& hero : state.characters)
    {
        // 每层从原始牌组独立建局，不把前一层掉落带进空装对照。
        ASSERT_EQ(hero.energy, setup.energy);
        ASSERT_EQ(hero.body.shields, 0);
        ASSERT_EQ(hero.attackBonus, 0);
        hero.body.health = hero.body.maxHealth;
        hero.attackBonus = weapon ? gear(weapon)->damage : 0;
        hero.body.shields = items != Treasures::None ? treasure(1)->shields : 0;
    }
    if (items == Treasures::Both)
    {
        // 固定一号位持有羽翼，同一玩家控制的二号位不获得额外能量。
        state.characters.front().energy += treasure(2)->energy;
    }
    auto battle = std::get<Battle>(Battle::restore(setup.cards, std::move(state)));
    for (int step = 0; step < 500; ++step)
    {
        const auto result = battle.submit(playNext(battle.state(), setup.cards));
        ASSERT_TRUE(result.accepted);
        ASSERT_EQ(result.error, Error::None);
        for (const auto& event : result.events)
        {
            const auto* hit = std::get_if<Hit>(&event);
            if (hit && std::holds_alternative<CharacterId>(hit->target))
            {
                results.damage += hit->healthLoss;
            }
        }
        if (battle.state().phase == Phase::Finished)
        {
            if (battle.state().outcome == Outcome::Victory)
            {
                ++results.wins;
                results.turns += battle.state().turn;
            }
            return;
        }
    }
    FAIL() << "战斗超过 500 步";
}

TEST(Balance, ShippedEncountersWithMatchedDecksAndEquipment)
{
    auto setup = loadCampaign();
    ASSERT_NE(gear(1), nullptr);
    ASSERT_NE(gear(3), nullptr);
    ASSERT_NE(treasure(1), nullptr);
    ASSERT_NE(treasure(2), nullptr);
    ASSERT_TRUE(treasure(1)->team);
    ASSERT_FALSE(treasure(2)->team);
    for (const std::size_t seats : {1U, 2U})
    {
        setup.seats = seats;
        setup.controllers.assign(seats, 0);
        setup.avatars.assign(seats, 0);
        setup.styles.assign(seats, 101);
        for (const auto target : {12U, 51U})
        {
            const auto start = target == 12 ? 1U : 2U;
            Totals base;
            for (setup.floor = start; setup.floor <= 3; ++setup.floor)
            {
                SCOPED_TRACE(seats);
                SCOPED_TRACE(target);
                SCOPED_TRACE(setup.floor);
                std::array<Totals, 5> samples{};
                Totals both;
                for (const auto seed : kSeeds)
                {
                    SCOPED_TRACE(seed);
                    setup.seed = seed;
                    auto state = opening(setup, target);
                    ASSERT_EQ(state.characters.size(), seats);
                    ASSERT_EQ(state.turn, 1U);
                    ASSERT_NO_FATAL_FAILURE(measure(setup, state, 0, Treasures::None, samples[0]));
                    ASSERT_NO_FATAL_FAILURE(measure(setup, state, 1, Treasures::None, samples[1]));
                    ASSERT_NO_FATAL_FAILURE(measure(setup, state, 3, Treasures::None, samples[2]));
                    ASSERT_NO_FATAL_FAILURE(measure(setup, state, 3, Treasures::Amber, samples[3]));
                    if (setup.floor == 3)
                    {
                        ASSERT_NO_FATAL_FAILURE(measure(setup, state, 3, Treasures::Both, both));
                    }
                    // 复用同一种子下浅层的起手与抽牌顺序，分离深度与洗牌波动。
                    auto shallow = setup;
                    shallow.floor = start;
                    const auto control = opening(shallow, target);
                    state.characters = control.characters;
                    state.targetState = control.targetState;
                    ASSERT_NO_FATAL_FAILURE(measure(setup, state, 0, Treasures::None, samples[4]));
                }
                std::cout << seats << " x " << target << " F" << setup.floor;
                for (const auto& totals : samples)
                {
                    EXPECT_EQ(totals.wins, kSeeds.size());
                    std::cout << " | " << totals.wins << "/" << totals.turns << "/"
                              << totals.damage;
                }
                if (setup.floor == 3)
                {
                    EXPECT_EQ(both.wins, kSeeds.size());
                    EXPECT_LE(both.turns, samples[3].turns);
                    std::cout << " | both " << both.wins << "/" << both.turns << "/" << both.damage;
                }
                std::cout << '\n';
                // 汇总后比较，避免将某次抓牌差异误判为武器削弱。
                EXPECT_LE(samples[1].turns, samples[0].turns);
                EXPECT_LE(samples[2].turns, samples[1].turns);
                EXPECT_LE(samples[3].damage, samples[2].damage);
                if (setup.floor == start)
                {
                    base = samples[0];
                    EXPECT_EQ(samples[4].turns, base.turns);
                    EXPECT_EQ(samples[4].damage, base.damage);
                }
                if (setup.floor == 3)
                {
                    const auto& deep = samples[4];
                    EXPECT_GE(deep.turns, base.turns);
                    EXPECT_GE(deep.damage, base.damage);
                    EXPECT_TRUE(deep.turns > base.turns || deep.damage > base.damage);
                }
            }
        }
    }
}

// 模拟房主发出的每份增量记录。先让一号位连续承受攻击，再由二号位单独出牌。
TEST(Balance, SurvivingSeatCompletesBattleAcrossReplicaUpdates)
{
    auto setup = loadCampaign();
    setup.seats = 2;
    setup.controllers = {0, 1};
    setup.avatars = {0, 0};
    setup.styles = {101, 101};
    auto host = std::get<Tower>(Tower::create(setup));
    Records peer;
    const auto sync = [&]
    {
        const auto current = RunArchive::capture(host);
        ASSERT_TRUE(RunArchive::merge(peer, RunArchive::encode(current, peer)));
        const auto restored = RunArchive::restore(setup, peer);
        ASSERT_TRUE(restored);
        ASSERT_EQ(runChecksum(host), runChecksum(*restored));
        if (host.battleState())
        {
            ASSERT_NE(restored->battleState(), nullptr);
            EXPECT_EQ(*host.battleState(), *restored->battleState());
        }
    };
    ASSERT_TRUE(host.vote(0, 12));
    ASSERT_NO_FATAL_FAILURE(sync());
    ASSERT_TRUE(host.vote(1, 12));
    ASSERT_NO_FATAL_FAILURE(sync());
    for (int i = 0; i < 500 && host.state().phase == RunPhase::Battle; ++i)
    {
        SCOPED_TRACE(i);
        const auto& state = *host.battleState();
        Command next;
        if (state.phase == Phase::Choosing && state.characters[0].body.health)
        {
            next = EndTurn{state.characters[state.characters[0].hasEnded ? 1 : 0].id};
        }
        else
        {
            next = playNext(state, setup.cards);
        }
        const auto update = host.submit(next);
        ASSERT_TRUE(update.accepted);
        ASSERT_EQ(update.error, Error::None);
        ASSERT_NO_FATAL_FAILURE(sync());
    }
    ASSERT_EQ(host.state().phase, RunPhase::Reward);
    EXPECT_EQ(host.state(0).health, 0);
    ASSERT_TRUE(host.reward(0, std::nullopt));
    ASSERT_NO_FATAL_FAILURE(sync());
    ASSERT_TRUE(host.reward(1, std::nullopt));
    ASSERT_NO_FATAL_FAILURE(sync());
    EXPECT_EQ(host.state().phase, RunPhase::Map);
    EXPECT_EQ(host.state(0).health, 1);
}
} // namespace
} // namespace milk::application

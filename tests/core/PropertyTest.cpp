#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::battle
{
namespace
{
constexpr EnemyId kEnemy{7};
constexpr DefinitionId kBurst{1};
constexpr DefinitionId kDraw{2};
constexpr std::uint64_t kBaseSeed = 0x4254544c45000000ULL;

struct Input
{
    std::size_t index;
    Command command;
};
using Trace = std::vector<Input>;

BattleSetup scenario(std::uint64_t seed)
{
    Enemy enemy{kEnemy};
    enemy.body.health = enemy.body.maxHealth = 120;
    enemy.body.defense = 1;
    enemy.body.shields = 2;
    std::vector<Character> actors;
    for (std::uint32_t seat = 0; seat < 2; ++seat)
    {
        Character actor{CharacterId{seat + 1}};
        actor.energy = actor.energyPerTurn = 2;
        actor.handSize = 3;
        actor.shuffleState = milk::random::next(seed);
        for (std::uint32_t i = 1; i <= 8; ++i)
        {
            actor.drawPile.push_back({CardId{seat * 8 + i}, i % 2 ? kBurst : kDraw});
        }
        actors.push_back(std::move(actor));
    }
    return {{{kBurst, 1, {Attack{2, 3}}}, {kDraw, 1, {Draw{1}, Attack{4}}}}, actors, {enemy}};
}

Command command(const Battle& battle, std::uint64_t value)
{
    const auto& state = battle.state();
    const auto& actor = state.characters.at((value >> 8) & 1U);
    if (value % 7 == 0)
    {
        return Play{actor.id, CardId{99}, EnemyId{999}};
    }
    if (state.phase == Phase::EnemyTurn)
    {
        return AdvanceEnemy{};
    }
    if (state.phase == Phase::Grace)
    {
        if (value % 3 == 0)
        {
            return UndoEnd{actor.id};
        }
        return Expire{state.window - (value % 5 == 0 ? 1 : 0)};
    }
    if (value % 4 == 0 || actor.hand.empty())
    {
        return EndTurn{actor.id};
    }
    const auto& play = actor.hand.at((value >> 16) % actor.hand.size());
    return Play{actor.id, play.id, value % 11 ? kEnemy : EnemyId{998}};
}

Trace generate(const BattleSetup& setup, std::uint64_t seed)
{
    auto battle = std::get<Battle>(Battle::create(setup));
    Trace trace;
    for (std::size_t i = 0; i < 96 && battle.state().phase != Phase::Finished; ++i)
    {
        trace.push_back({i, command(battle, milk::random::next(seed))});
        static_cast<void>(battle.submit(trace.back().command));
    }
    return trace;
}

enum class Violation
{
    None,
    Restore,
    RejectedMutation,
    Divergence
};

struct Result
{
    Violation failure = Violation::None;
    int accepted = 0;
    int rejected = 0;
};

Result replay(const BattleSetup& setup, const Trace& trace)
{
    auto battle = std::get<Battle>(Battle::create(setup));
    Result result;
    for (const auto& input : trace)
    {
        const auto before = battle.state();
        auto restored = Battle::restore(setup.cards, before);
        auto* copy = std::get_if<Battle>(&restored);
        if (!copy)
        {
            return {Violation::Restore};
        }
        const auto update = battle.submit(input.command);
        if (!update.accepted && (!update.events.empty() || battle.state() != before))
        {
            return {Violation::RejectedMutation};
        }
        const auto again = copy->submit(input.command);
        if (again.accepted != update.accepted || again.error != update.error ||
            again.events != update.events || copy->state() != battle.state())
        {
            return {Violation::Divergence};
        }
        ++(update.accepted ? result.accepted : result.rejected);
    }
    return result;
}

// 按块删除，再逐条删除直到不能继续。只保留能够触发同类故障的子序列，不重抽随机指令。
Trace minimize(Trace current, const auto& reproduces)
{
    for (auto width = current.size(); width > 0; width /= 2)
    {
        std::size_t first = 0;
        while (first + width <= current.size())
        {
            auto candidate = current;
            candidate.erase(candidate.begin() + first, candidate.begin() + first + width);
            if (reproduces(candidate))
            {
                current = std::move(candidate);
                first = 0;
            }
            else
            {
                ++first;
            }
        }
    }
    return current;
}

TEST(BattleProperty, MixedCommandsPreserveRejectedInputsAndResumeAtEveryBoundary)
{
    int accepted = 0;
    int rejected = 0;
    for (std::uint64_t seed = kBaseSeed; seed < kBaseSeed + 32; ++seed)
    {
        const auto setup = scenario(seed);
        const auto trace = generate(setup, seed);
        const auto result = replay(setup, trace);
        if (result.failure != Violation::None)
        {
            const auto reduced =
                minimize(trace,
                         [&](const Trace& sequence)
                         {
                             return replay(setup, sequence).failure == result.failure;
                         });
            std::string indices;
            for (const auto& input : reduced)
            {
                indices += " " + std::to_string(input.index);
            }
            FAIL() << "seed=" << seed << " violation=" << static_cast<int>(result.failure)
                   << " kept input indices=" << indices;
        }
        accepted += result.accepted;
        rejected += result.rejected;
    }
    EXPECT_GT(accepted, 500);
    EXPECT_GT(rejected, 500);
}

TEST(BattleProperty, FailingSubsequenceKeepsTheOriginalOrderAndNoRedundantInput)
{
    const auto trace = generate(scenario(kBaseSeed), kBaseSeed);
    ASSERT_GT(trace.size(), 13U);
    const auto reduced =
        minimize(trace,
                 [](const Trace& sequence)
                 {
                     const auto has = [&](std::size_t index)
                     {
                         return std::ranges::find(sequence, index, &Input::index) != sequence.end();
                     };
                     return has(3) && has(13);
                 });
    ASSERT_EQ(reduced.size(), 2U);
    EXPECT_EQ(reduced[0].index, 3U);
    EXPECT_EQ(reduced[1].index, 13U);
}
} // namespace
} // namespace milk::battle

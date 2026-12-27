#include "milk/application/Room.hpp"

#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
// FNV-1a 仅用于发现规则或副本不一致。所有数值固定为小端 64 位，
// 不依赖平台的 sizeof(size_t)、结构对齐或 char 符号性。
class Checksum
{
public:
    template <typename... T>
    void fields(const T&... values)
    {
        (write(values), ...);
    }

    std::uint64_t value() const
    {
        return mValue;
    }

private:
    void byte(std::uint8_t data)
    {
        mValue ^= data;
        mValue *= 1099511628211ULL;
    }

    template <typename T>
        requires(std::is_integral_v<T> || std::is_enum_v<T>)
    void write(T value)
    {
        auto bits = static_cast<std::uint64_t>(value);
        for (int i = 0; i < 8; ++i)
        {
            byte(static_cast<std::uint8_t>(bits));
            bits >>= 8;
        }
    }

    void write(const std::string& text)
    {
        write(text.size());
        for (char data : text)
        {
            byte(static_cast<std::uint8_t>(data));
        }
    }

    template <typename T>
    void write(const std::vector<T>& items)
    {
        write(items.size());
        for (const auto& item : items)
        {
            write(item);
        }
    }

    template <typename T>
    void write(const std::optional<T>& item)
    {
        write(item.has_value());
        if (item)
        {
            write(*item);
        }
    }

    void write(const battle::CardDefinition& card)
    {
        fields(card.id, card.cost, card.steps, card.priority, card.exhaust);
    }

    void write(const battle::Step& step)
    {
        write(step.index());
        std::visit(
            [this](const auto& effect)
            {
                using Effect = std::decay_t<decltype(effect)>;
                if constexpr (std::is_same_v<Effect, battle::Attack>)
                {
                    fields(effect.amount, effect.hits, effect.target);
                }
                else if constexpr (std::is_same_v<Effect, battle::Draw> ||
                                   std::is_same_v<Effect, battle::Shield>)
                {
                    write(effect.count);
                }
                else if constexpr (std::is_same_v<Effect, battle::Heal>)
                {
                    write(effect.amount);
                }
                else if constexpr (std::is_same_v<Effect, battle::GainEnergy>)
                {
                    fields(effect.amount, effect.isTeam);
                }
                else if constexpr (std::is_same_v<Effect, battle::Drain>)
                {
                    write(effect.attackIndex);
                }
                else
                {
                    static_assert(std::is_same_v<Effect, battle::KillReward>);
                    fields(effect.attackIndex, effect.amount);
                }
            },
            step);
    }

    void write(const Node& node)
    {
        fields(node.id, node.name, node.kind, node.next, node.enemies, node.heal);
    }

    void write(const battle::Fighter& body)
    {
        fields(body.health,
               body.maxHealth,
               body.defense,
               body.block,
               body.shields,
               body.counterDamage,
               body.deathDamage,
               body.reviveHealth);
    }

    void write(const battle::Enemy& enemy)
    {
        fields(enemy.id, enemy.body, enemy.attack);
    }

    void write(const battle::BattleCard& card)
    {
        fields(card.id, card.definition);
    }

    void write(const RunState& player)
    {
        fields(player.phase,
               player.health,
               player.maxHealth,
               player.deck,
               player.path,
               player.choices,
               player.rewards,
               player.rewardConfirmed,
               player.rewardChoice);
    }

    void write(const battle::Character& hero)
    {
        fields(hero.id,
               hero.body,
               hero.energy,
               hero.energyPerTurn,
               hero.hand,
               hero.drawPile,
               hero.discard,
               hero.hasEnded,
               hero.hasSkipped,
               hero.handSize,
               hero.shuffleState,
               hero.exhausted);
    }

    void write(const battle::StepResult& step)
    {
        fields(step.status, step.healthLoss, step.kills, step.healthRestored, step.drawnCards);
    }

    void write(const battle::PendingAction& action)
    {
        fields(action.id,
               action.source,
               action.card,
               action.target,
               action.reservedCost,
               action.results,
               action.hasAppliedEffect);
    }

    void write(const battle::BattleState& state)
    {
        fields(state.characters,
               state.enemies,
               state.pending,
               state.firstSeat,
               state.phase,
               state.outcome,
               state.turn,
               state.round,
               state.nextAction,
               state.window);
    }

    std::uint64_t mValue = 14695981039346656037ULL;
};
} // namespace

std::uint64_t rulesChecksum(const RunSetup& setup)
{
    Checksum sum;
    sum.fields(setup.cards,
               setup.deck,
               setup.nodes,
               setup.entries,
               setup.maxHealth,
               setup.energy,
               setup.handSize);
    return sum.value();
}

std::uint64_t runChecksum(const Run& run)
{
    Checksum sum;
    sum.fields(run.seats());
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        sum.fields(run.state(seat));
    }
    const auto* state = run.battleState();
    sum.fields(state != nullptr);
    if (state)
    {
        sum.fields(*state);
    }
    return sum.value();
}
} // namespace milk::application

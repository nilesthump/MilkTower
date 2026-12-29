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
    explicit Checksum(bool extended)
        : mExtended(extended)
    {
    }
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
        fields(card.id,
               card.cost,
               card.steps,
               card.priority,
               card.exhaust,
               card.kind,
               card.targetLoss,
               card.rules);
    }

    void write(const battle::StepRule& rule)
    {
        fields(rule.timing, rule.condition, rule.from);
    }

    void write(const battle::ReactionRule& rule)
    {
        fields(rule.kind,
               rule.priority,
               rule.remaining,
               rule.amount,
               rule.stage,
               rule.condition,
               rule.effect);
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
                    fields(effect.amount,
                           effect.hits,
                           effect.target,
                           effect.batch,
                           effect.source,
                           effect.order);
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

    void write(NodeId id)
    {
        write(id.value);
    }

    void write(const Node& node)
    {
        fields(node.id,
               node.name,
               node.kind,
               node.next,
               node.enemies,
               node.heal,
               node.encounters,
               node.scale,
               node.seed,
               node.encounterState,
               node.encounterId,
               node.revealed,
               node.options,
               node.decision,
               node.offerCount,
               node.refresh.price,
               node.refresh.owner,
               node.refresh.limit,
               node.refreshCount,
               node.offerPool,
               node.branches,
               node.storyStep);
    }

    void write(const StoryStep& step)
    {
        fields(step.id, step.name, step.options, step.decision);
    }

    void write(const NodeOption& item)
    {
        fields(item.id,
               item.name,
               item.price,
               item.owner,
               item.stock,
               item.card,
               item.heal,
               item.gold,
               item.minCharacters,
               item.minParticipants,
               item.next);
    }

    void write(const VotePolicy& vote)
    {
        fields(vote.method, vote.unit, vote.tie, vote.weights);
    }

    void write(const Mode& mode)
    {
        fields(mode.minParticipants,
               mode.maxParticipants,
               mode.minCharacters,
               mode.maxCharacters,
               mode.allowDuplicates,
               mode.route,
               mode.startingGold,
               mode.teamGold,
               mode.avatarCount,
               mode.transfers.betweenCharacters,
               mode.transfers.deposit,
               mode.transfers.withdraw);
    }

    void write(const ScaleRule& rule)
    {
        fields(rule.characters,
               rule.healthPercent,
               rule.attackPercent,
               rule.enemyLimit,
               rule.rewardCount);
    }

    void write(const Encounter& encounter)
    {
        fields(encounter.id,
               encounter.enemies,
               encounter.minCharacters,
               encounter.maxHealthPercent);
    }

    void write(const PathRequirement& rule)
    {
        fields(rule.kind, rule.minimum, rule.everyPath, rule.preferred);
    }

    void write(const StageDefinition& stage)
    {
        fields(stage.chapter,
               stage.templateId,
               stage.algorithm,
               stage.maxAttempts,
               stage.floors,
               stage.shuffleFloors,
               stage.requirements);
    }

    void write(const GenerationReport& report)
    {
        fields(report.chapter,
               report.templateId,
               report.algorithm,
               report.seed,
               report.startingCharacters,
               report.attempts,
               report.selectedAttempt,
               report.missedPreferences,
               report.mapState);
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
               body.reviveHealth,
               body.reactions);
    }

    void write(const battle::Enemy& enemy)
    {
        fields(enemy.id, enemy.body, enemy.attack);
        if (mExtended)
        {
            fields(enemy.species, enemy.rainShield);
        }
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
               player.rewardChoice,
               player.rewardState,
               player.gold,
               player.routeVote,
               player.option,
               player.confirmed);
        if (mExtended)
        {
            const auto& inv = player.inventory;
            fields(inv.weapon, inv.bag, inv.treasures, inv.removed);
        }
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
        if (mExtended)
        {
            fields(hero.attackBonus);
        }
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

    bool mExtended;
    std::uint64_t mValue = 14695981039346656037ULL;
};

std::uint64_t checksumRun(const Run& run, bool includeTargetState)
{
    const bool extended = run.economy().enabled || run.world().floors > 1;
    Checksum sum(extended);
    if (extended)
    {
        sum.fields(run.floor(),
                   run.completed(),
                   run.styles(),
                   run.wallets(),
                   run.playerIds(),
                   run.ledger().size());
        for (const auto& entry : run.ledger())
        {
            sum.fields(entry.player, entry.amount, entry.balance, entry.reason);
        }
    }
    sum.fields(run.seats(),
               run.generation(),
               run.nodes(),
               run.controllers(),
               run.avatars(),
               run.controlVersion(),
               run.teamGold(),
               run.conflict());
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        sum.fields(run.state(seat));
    }
    const auto* state = run.battleState();
    sum.fields(state != nullptr);
    if (state)
    {
        sum.fields(*state);
        if (includeTargetState)
        {
            sum.fields(state->targetState);
        }
    }
    return sum.value();
}
} // namespace

std::uint64_t rulesChecksum(const RunSetup& setup)
{
    const auto& e = setup.economy;
    const auto& w = setup.world;
    const bool extended = e.enabled || w.floors > 1;
    Checksum sum(extended);
    if (extended)
    {
        sum.fields(e.enabled, e.battleGold, e.bossGold, e.removePrice, e.capacity);
        sum.fields(w.floors,
                   w.bossFloors,
                   w.treasureWeight,
                   w.storyWeight,
                   w.shopWeight,
                   w.healthGrowth,
                   w.attackGrowth,
                   w.bossHealthGrowth,
                   w.bossAttackGrowth,
                   w.rainSteps,
                   w.rainHeal,
                   w.wetlands,
                   w.mushrooms,
                   w.bats);
    }
    sum.fields(setup.cards,
               setup.deck,
               setup.nodes,
               setup.entries,
               setup.maxHealth,
               setup.energy,
               setup.handSize,
               setup.stage,
               setup.scale,
               setup.mode);
    // 未声明角色牌组时严格保留旧规则包的字节序列。
    if (!setup.loadouts.empty())
    {
        sum.fields(setup.loadouts.size());
        for (const auto& loadout : setup.loadouts)
        {
            if (extended)
            {
                sum.fields(loadout.id, loadout.avatar, loadout.bonusGold);
            }
            sum.fields(loadout.name, loadout.style, loadout.deck, loadout.rewards);
        }
    }
    return sum.value();
}

std::uint64_t runChecksum(const Run& run)
{
    return checksumRun(run, true);
}

std::uint64_t legacyRunChecksum(const Run& run)
{
    // 仅用于验证升级前的 v1 战斗快照，旧记录没有独立目标流。
    return checksumRun(run, false);
}
} // namespace milk::application

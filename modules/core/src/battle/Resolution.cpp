#include "battle/Resolution.hpp"

#include "effect/Damage.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace milk::battle
{
namespace
{
constexpr std::size_t kMaxReactionDepth = 64;

// 批内角色与敌人不离开容器。借用只在当前批次有效，不会进入快照或待执行动作。
struct Unit
{
    UnitId id;
    std::reference_wrapper<Fighter> body;
};

enum class Trigger
{
    Counter,
    OnDeath,
    Revive
};

struct Reaction
{
    Trigger trigger;
    Unit source;
    Unit target;
    std::size_t depth;
};

struct Elimination
{
    std::size_t characters = 0;
    std::size_t enemies = 0;

    void record(UnitId unit, std::size_t order)
    {
        auto& marker = std::holds_alternative<CharacterId>(unit) ? characters : enemies;
        marker = order;
    }

    [[nodiscard]] Outcome outcome(const BattleState& state) const
    {
        // 非空队伍忽略最近一次死亡。全灭时最后一名成员的死亡序号就是清空序号。
        const auto isAlive = [](const auto& unit)
        {
            return unit.body.health > 0;
        };
        const bool lostPlayers = characters && std::ranges::none_of(state.characters, isAlive);
        const bool lostEnemies = enemies && std::ranges::none_of(state.enemies, isAlive);
        if (lostEnemies && (!lostPlayers || enemies < characters))
        {
            return Outcome::Victory;
        }
        return lostPlayers ? Outcome::Defeat : Outcome::Ongoing;
    }
};

Error addDirectHit(StepResult& result, const HitResult& hit, bool killed)
{
    if (result.healthLoss > std::numeric_limits<std::int64_t>::max() - hit.healthLost ||
        (killed && result.kills == std::numeric_limits<int>::max()))
    {
        return Error::Overflow;
    }
    result.status = StepStatus::Applied;
    result.healthLoss += hit.healthLost;
    if (killed)
    {
        ++result.kills;
    }
    return Error::None;
}

class Batch
{
public:
    explicit Batch(Resolution& context)
        : mContext(context)
    {
    }

    Error strike(Unit source, Unit target, int amount, std::size_t depth, StepResult* directResult)
    {
        if (depth > kMaxReactionDepth || mContext.remaining == 0)
        {
            return fail(Error::BudgetExceeded, source.id, target.id);
        }
        --mContext.remaining;
        Fighter& victim = target.body;
        const HitResult hit = applyDamage(victim, amount);
        mContext.events.emplace_back(
            Hit{source.id, target.id, hit.healthLost, hit.blockSpent, hit.consumedShield});

        const bool killed = victim.health == 0;
        if (killed)
        {
            mContext.events.emplace_back(Died{target.id});
            mElimination.record(target.id, mContext.events.size());
            if (victim.deathDamage > 0 || victim.reviveHealth > 0)
            {
                mStack.push_back({Trigger::OnDeath, target, source, depth + 1});
            }
        }
        else if (victim.counterDamage > 0)
        {
            mStack.push_back({Trigger::Counter, target, source, depth + 1});
        }

        // 只有原攻击的命中计入吸血和击杀。反击及亡语沿用同一伤害原语，但独立归属。
        const Error error = directResult ? addDirectHit(*directResult, hit, killed) : Error::None;
        return error == Error::None ? error : fail(error, source.id, target.id);
    }

    Error finish()
    {
        // 每次直接命中最多产生一条反应。按命中顺序出栈，子链压在未处理的同级之前。
        std::ranges::reverse(mStack);
        while (!mStack.empty())
        {
            const Reaction reaction = mStack.back();
            mStack.pop_back();
            // 反应指向触发这次命中的来源。只保留祖先，不能把上一条同级反应带进诊断。
            mAncestors.resize(reaction.depth - 1);
            mAncestors.push_back(reaction.target.id);
            const Error error = react(reaction);
            if (error != Error::None)
            {
                return error;
            }
        }
        mContext.state.outcome = mElimination.outcome(mContext.state);
        return Error::None;
    }

private:
    Error fail(Error error, UnitId source, std::optional<UnitId> target = std::nullopt)
    {
        mAncestors.push_back(source);
        if (target)
        {
            mAncestors.push_back(*target);
        }
        mContext.failureChain = std::move(mAncestors);
        return error;
    }

    Error react(const Reaction& reaction)
    {
        const auto& [trigger, source, target, depth] = reaction;
        Fighter& owner = source.body;
        const bool isAlive = owner.health > 0;
        if ((trigger == Trigger::Counter) != isAlive)
        {
            return Error::None;
        }
        if (trigger == Trigger::Revive)
        {
            if (depth > kMaxReactionDepth || mContext.remaining == 0)
            {
                return fail(Error::BudgetExceeded, source.id);
            }
            --mContext.remaining;
            owner.health = std::exchange(owner.reviveHealth, 0);
            mElimination.record(source.id, 0);
            mContext.events.emplace_back(Revived{source.id});
            return Error::None;
        }

        // 先压入复活，从而让亡语及其子反应全部结清后再复活。
        if (trigger == Trigger::OnDeath && owner.reviveHealth > 0)
        {
            mStack.push_back({Trigger::Revive, source, target, depth});
        }
        const int amount = isAlive ? owner.counterDamage : owner.deathDamage;
        if (amount == 0 || target.body.get().health == 0)
        {
            return Error::None;
        }
        return strike(source, target, amount, depth, nullptr);
    }

    Resolution& mContext;
    Elimination mElimination;
    std::vector<Reaction> mStack;
    std::vector<UnitId> mAncestors;
};
} // namespace

Error resolveAttack(Resolution& context,
                    CharacterId source,
                    std::optional<EnemyId> target,
                    const Attack& attack,
                    StepResult& result)
{
    auto& state = context.state;
    const auto actor = std::ranges::find(state.characters, source, &Character::id);
    if (actor == state.characters.end() || actor->body.health == 0)
    {
        result.status = StepStatus::SourceLost;
        return Error::None;
    }

    result.status = StepStatus::TargetLost;
    for (int wave = 0; wave < attack.hits; ++wave)
    {
        Batch batch(context);
        bool hitAny = false;
        // 战位固定，批内反应延后，下一波才重新选取存活目标。
        for (Enemy& enemy : state.enemies)
        {
            if (enemy.body.health == 0 || (attack.target == Target::Selected && target != enemy.id))
            {
                continue;
            }
            hitAny = true;
            const Error error = batch.strike({source, actor->body},
                                             {enemy.id, enemy.body},
                                             attack.amount,
                                             0,
                                             &result);
            if (error != Error::None)
            {
                return error;
            }
        }
        if (!hitAny)
        {
            break;
        }
        const Error error = batch.finish();
        if (error != Error::None || state.outcome != Outcome::Ongoing || actor->body.health == 0)
        {
            return error;
        }
    }
    return Error::None;
}

Error resolveEnemyAttack(Resolution& context, EnemyId source, CharacterId target, int amount)
{
    auto& state = context.state;
    const auto enemy = std::ranges::find(state.enemies, source, &Enemy::id);
    const auto actor = std::ranges::find(state.characters, target, &Character::id);
    if (enemy == state.enemies.end() || actor == state.characters.end() ||
        enemy->body.health == 0 || actor->body.health == 0)
    {
        return Error::InvalidTarget;
    }
    Batch batch(context);
    const Error error =
        batch.strike({source, enemy->body}, {target, actor->body}, amount, 0, nullptr);
    return error == Error::None ? batch.finish() : error;
}
} // namespace milk::battle

#include "battle/Resolution.hpp"

#include "effect/Damage.hpp"
#include "effect/Fighter.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <tuple>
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
    int amount = 0;
    int stage = 0;
    int priority = 0;
    std::size_t event = 0;
    std::size_t ability = 0;
    std::size_t sequence = 0;
    ReactionEffect effect = ReactionEffect::Damage;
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

    Error strike(Unit source,
                 Unit target,
                 int amount,
                 std::size_t depth,
                 StepResult* directResult,
                 bool newBeat = true)
    {
        if (depth > kMaxReactionDepth || mContext.remaining == 0)
        {
            return fail(Error::BudgetExceeded, source.id, target.id);
        }
        --mContext.remaining;
        Fighter& victim = target.body;
        const HitResult hit = applyDamage(victim, amount);
        mContext.events.emplace_back(
            Hit{source.id, target.id, hit.healthLost, hit.blockSpent, hit.consumedShield, newBeat});

        const bool killed = victim.health == 0;
        if (killed)
        {
            mContext.events.emplace_back(Died{target.id});
            mElimination.record(target.id, mContext.events.size());
        }
        enqueue(target, source, depth + 1, killed, hit.healthLost);

        // 只有原攻击的命中计入吸血和击杀。反击及亡语沿用同一伤害原语，但独立归属。
        const Error error = directResult ? addDirectHit(*directResult, hit, killed) : Error::None;
        return error == Error::None ? error : fail(error, source.id, target.id);
    }

    Error finish()
    {
        // 只排序同一父节点的新反应。子链仍压在未处理的同级前面。
        order(0);
        while (!mStack.empty())
        {
            const Reaction reaction = mStack.back();
            mStack.pop_back();
            // 反应指向触发这次命中的来源。只保留祖先，不能把上一条同级反应带进诊断。
            mAncestors.resize(reaction.depth - 1);
            mAncestors.push_back(reaction.target.id);
            const auto first = mStack.size();
            const Error error = react(reaction);
            order(first);
            if (error != Error::None)
            {
                return error;
            }
        }
        mAncestors.clear();
        if (mContext.state.outcome == Outcome::Ongoing)
        {
            mContext.state.outcome = mElimination.outcome(mContext.state);
        }
        return Error::None;
    }

private:
    void enqueue(Unit owner, Unit target, std::size_t depth, bool killed, int lost)
    {
        auto& body = owner.body.get();
        const auto event = mContext.events.size();
        const Trigger type = killed ? Trigger::OnDeath : Trigger::Counter;
        const auto amount = killed ? body.deathDamage : body.counterDamage;
        if (amount > 0)
        {
            mStack.push_back({type, owner, target, depth, amount, 0, 0, event, 0, mSequence++});
        }
        for (std::size_t i = 0; i < body.reactions.size(); ++i)
        {
            auto& rule = body.reactions[i];
            if (!rule.remaining || (rule.kind == ReactionKind::Death) != killed)
            {
                continue;
            }
            if (rule.condition == Condition::Damaged ? lost == 0
                                                     : !fighterCondition(rule.condition, body))
            {
                continue;
            }
            // 占用次数必须早于下一次命中或子链。失败时整份候选战场被丢弃。
            --rule.remaining;
            mStack.push_back({type,
                              owner,
                              target,
                              depth,
                              rule.amount,
                              rule.stage,
                              rule.priority,
                              event,
                              i + 1,
                              mSequence++,
                              rule.effect});
        }
        if (killed && body.reviveHealth > 0)
        {
            // 复活在同一死亡事件的所有亡语之后执行。
            mStack.push_back({Trigger::Revive,
                              owner,
                              target,
                              depth,
                              0,
                              std::numeric_limits<int>::max(),
                              std::numeric_limits<int>::min(),
                              event,
                              body.reactions.size() + 1,
                              mSequence++});
        }
    }

    void order(std::size_t first)
    {
        if (mStack.size() - first < 2)
        {
            return;
        }
        auto key = [](const Reaction& r)
        {
            return std::tuple{r.stage,
                              -static_cast<std::int64_t>(r.priority),
                              r.event,
                              r.source.id,
                              r.ability,
                              r.sequence};
        };
        std::sort(mStack.begin() + static_cast<std::ptrdiff_t>(first),
                  mStack.end(),
                  [&](const Reaction& left, const Reaction& right)
                  {
                      return key(left) > key(right);
                  });
    }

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

    static std::optional<Unit> vacancy(auto& team, UnitId source)
    {
        for (auto& member : team)
        {
            if (!member.body.health && source != UnitId{member.id})
            {
                return Unit{member.id, member.body};
            }
        }
        return std::nullopt;
    }

    Error applySupport(const Reaction& reaction)
    {
        auto target = reaction.source;
        if (reaction.effect == ReactionEffect::Summon)
        {
            // 就地补入第一个空战位，保留其稳定身份、已消耗次数和手牌。禁止替换活人。
            auto& state = mContext.state;
            const auto slot = std::holds_alternative<CharacterId>(target.id)
                                  ? vacancy(state.characters, target.id)
                                  : vacancy(state.enemies, target.id);
            if (!slot)
            {
                return Error::None;
            }
            target = *slot;
        }
        if (reaction.depth > kMaxReactionDepth || !mContext.remaining)
        {
            return fail(Error::BudgetExceeded, reaction.source.id, target.id);
        }
        --mContext.remaining;
        Fighter& body = target.body;
        int amount = reaction.amount;
        if (reaction.effect == ReactionEffect::Shield)
        {
            const auto error = applyShield(body, Shield{amount});
            if (error != Error::None)
            {
                return fail(error, reaction.source.id, target.id);
            }
        }
        else
        {
            amount = applyHeal(body, amount);
            if (reaction.effect == ReactionEffect::Summon)
            {
                mElimination.record(target.id, 0);
            }
        }
        mContext.events.emplace_back(
            ReactionApplied{reaction.source.id, target.id, reaction.effect, amount});
        return Error::None;
    }

    Error react(const Reaction& reaction)
    {
        const auto trigger = reaction.trigger;
        const auto& source = reaction.source;
        const auto& target = reaction.target;
        const auto depth = reaction.depth;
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

        if (reaction.effect != ReactionEffect::Damage)
        {
            return applySupport(reaction);
        }
        const int amount = reaction.amount;
        if (amount == 0 || target.body.get().health == 0)
        {
            return Error::None;
        }
        return strike(source, target, amount, depth, nullptr);
    }

    std::size_t mSequence = 0;
    Resolution& mContext;
    Elimination mElimination;
    std::vector<Reaction> mStack;
    std::vector<UnitId> mAncestors;
};

bool sourceAllowed(const Fighter& actor, SourcePolicy policy)
{
    return policy == SourcePolicy::PersistAfterDeath ||
           ((policy == SourcePolicy::RequireAlive) == (actor.health > 0));
}

std::vector<Enemy*>
targets(BattleState& state, const Attack& attack, std::optional<EnemyId> selected, TargetLoss loss)
{
    std::vector<Enemy*> result;
    for (auto& enemy : state.enemies)
    {
        if (enemy.body.health > 0)
        {
            result.push_back(&enemy);
        }
    }
    if (!attack.order.empty())
    {
        // 排序只改变本次命中的遍历顺序，未列出的实例保持原战位顺序。
        std::stable_sort(result.begin(),
                         result.end(),
                         [&](const Enemy* a, const Enemy* b)
                         {
                             return std::ranges::find(attack.order, a->id) <
                                    std::ranges::find(attack.order, b->id);
                         });
    }
    if (attack.target == Target::RandomEnemy && !result.empty())
    {
        // 每个批次只采样一次，候选顺序与群攻相同。失败重试时由候选战场回滚随机流。
        return {result[random::index(result.size(), state.targetState)]};
    }
    if (attack.target == Target::Selected)
    {
        const auto it = std::ranges::find_if(result,
                                             [&](const Enemy* enemy)
                                             {
                                                 return selected == enemy->id;
                                             });
        if (it != result.end())
        {
            return {*it};
        }
        if (loss == TargetLoss::Retarget && !result.empty())
        {
            return {result.front()};
        }
        return {};
    }
    return result;
}
} // namespace

Error resolveAttack(Resolution& context,
                    CharacterId source,
                    std::optional<EnemyId> target,
                    const Attack& attack,
                    StepResult& result,
                    TargetLoss targetLoss,
                    int firstWaveBonus)
{
    auto& state = context.state;
    const auto actor = std::ranges::find(state.characters, source, &Character::id);
    if (actor == state.characters.end() || !sourceAllowed(actor->body, attack.source))
    {
        result.status = StepStatus::SourceLost;
        return Error::None;
    }
    result.status = StepStatus::TargetLost;
    Batch batch(context);
    auto group = targets(state, attack, target, targetLoss);
    bool any = false;
    for (int wave = 0; wave < attack.hits; ++wave)
    {
        if (wave && attack.batch != BatchMode::Combined)
        {
            group = targets(state, attack, target, targetLoss);
        }
        if (group.empty())
        {
            break;
        }
        bool first = true;
        for (auto* enemy : group)
        {
            if (enemy->body.health == 0)
            {
                continue;
            }
            const int bonus = wave == 0 ? firstWaveBonus : 0;
            if (attack.amount > std::numeric_limits<int>::max() - bonus)
            {
                return Error::Overflow;
            }
            any = true;
            const auto error = batch.strike({source, actor->body},
                                            {enemy->id, enemy->body},
                                            attack.amount + bonus,
                                            0,
                                            &result,
                                            first || attack.batch == BatchMode::PerTarget);
            first = false;
            if (error != Error::None)
            {
                return error;
            }
            if (attack.batch == BatchMode::PerTarget)
            {
                const auto settled = batch.finish();
                if (settled != Error::None || state.outcome != Outcome::Ongoing ||
                    !sourceAllowed(actor->body, attack.source))
                {
                    return settled;
                }
            }
        }
        if (attack.batch == BatchMode::PerWave)
        {
            const auto settled = batch.finish();
            if (settled != Error::None || state.outcome != Outcome::Ongoing ||
                !sourceAllowed(actor->body, attack.source))
            {
                return settled;
            }
        }
    }
    return attack.batch == BatchMode::Combined && any ? batch.finish() : Error::None;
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

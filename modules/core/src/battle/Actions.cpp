#include "battle/Actions.hpp"

#include "battle/Resolution.hpp"
#include "effect/Fighter.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"
#include "rules/Validation.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <tuple>
#include <utility>
#include <variant>

namespace milk::battle
{
void drawCards(Character& actor, int count)
{
    auto remaining = static_cast<std::size_t>(count);
    while (remaining > 0)
    {
        if (actor.drawPile.empty())
        {
            if (!actor.handSize || actor.discard.empty())
            {
                break;
            }
            actor.drawPile.swap(actor.discard);
            random::shuffle(actor.drawPile, actor.shuffleState);
        }
        const auto taken = std::min(actor.drawPile.size(), remaining);
        const auto end = actor.drawPile.begin() + static_cast<std::ptrdiff_t>(taken);
        actor.hand.insert(actor.hand.end(), actor.drawPile.begin(), end);
        actor.drawPile.erase(actor.drawPile.begin(), end);
        remaining -= taken;
    }
}

namespace
{
Error gainEnergy(BattleState& state, Character& actor, GainEnergy gain)
{
    if (!gain.isTeam)
    {
        return increase(actor.energy, gain.amount);
    }
    for (auto& member : state.characters)
    {
        if (member.body.health > 0 && increase(member.energy, gain.amount) != Error::None)
        {
            return Error::Overflow;
        }
    }
    return Error::None;
}

// 只读已经完成的步骤。索引及引用的步骤类型在建局时验证。
struct ExecuteStep
{
    Resolution& context;
    Character& actor;
    const PendingAction& action;
    StepResult& result;
    const CardDefinition& card;

    Error operator()(const Attack& attack) const
    {
        int bonus = 0;
        if (actor.attackBonus && card.kind == ActionKind::Card)
        {
            const auto first = std::ranges::find_if(card.steps,
                                                    [](const Step& step)
                                                    {
                                                        return std::holds_alternative<Attack>(step);
                                                    });
            if (first != card.steps.end() && &*first == &card.steps[action.results.size()])
            {
                bonus = actor.attackBonus;
            }
        }
        return resolveAttack(context,
                             actor.id,
                             action.target,
                             attack,
                             result,
                             card.targetLoss,
                             bonus);
    }
    Error operator()(Draw draw) const
    {
        const std::size_t before = actor.hand.size();
        drawCards(actor, draw.count);
        for (std::size_t index = before; index < actor.hand.size(); ++index)
        {
            result.drawnCards.push_back(actor.hand[index].id);
        }
        return Error::None;
    }
    Error operator()(Heal heal) const
    {
        result.healthRestored = applyHeal(actor.body, heal.amount);
        return Error::None;
    }
    Error operator()(Shield shield) const
    {
        return applyShield(actor.body, shield);
    }
    Error operator()(GainEnergy gain) const
    {
        return gainEnergy(context.state, actor, gain);
    }
    Error operator()(Drain drain) const
    {
        const auto loss = action.results[drain.attackIndex].healthLoss;
        if (loss == 0)
        {
            result.status = StepStatus::ConditionFailed;
        }
        else
        {
            result.healthRestored = applyHeal(actor.body, loss);
        }
        return Error::None;
    }
    Error operator()(KillReward reward) const
    {
        if (action.results[reward.attackIndex].kills == 0)
        {
            result.status = StepStatus::ConditionFailed;
            return Error::None;
        }
        return increase(actor.energy, reward.amount);
    }
};

bool conditionMet(const StepRule& rule, const PendingAction& action, const Fighter& body)
{
    switch (rule.condition)
    {
        case Condition::Always:
        case Condition::Wounded:
        case Condition::Shielded:
            return fighterCondition(rule.condition, body);
        case Condition::Applied:
            return action.results[rule.from].status == StepStatus::Applied;
        case Condition::Damaged:
            return action.results[rule.from].healthLoss > 0;
        case Condition::Killed:
            return action.results[rule.from].kills > 0;
        case Condition::TargetLost:
            return action.results[rule.from].status == StepStatus::TargetLost;
        case Condition::Drawn:
            return !action.results[rule.from].drawnCards.empty();
        case Condition::Restored:
            return action.results[rule.from].healthRestored > 0;
    }
    return false;
}

Error executeSteps(Resolution& context,
                   Character& actor,
                   PendingAction& action,
                   const CardDefinition& card)
{
    while (action.results.size() < card.steps.size())
    {
        const std::size_t index = action.results.size();
        const Step& step = card.steps[index];
        if (context.state.phase == Phase::Choosing && delayed(card, index))
        {
            break;
        }
        context.failedStep = index;
        if (context.remaining == 0)
        {
            return Error::BudgetExceeded;
        }
        --context.remaining;
        StepResult result;
        if (actor.body.health == 0 && !std::holds_alternative<Attack>(step))
        {
            result.status = StepStatus::SourceLost;
        }
        else if (!card.rules.empty() && !conditionMet(card.rules[index], action, actor.body))
        {
            result.status = StepStatus::ConditionFailed;
        }
        else
        {
            const Error error = std::visit(ExecuteStep{context, actor, action, result, card}, step);
            if (error != Error::None)
            {
                return error;
            }
        }
        context.failedStep.reset();
        action.hasAppliedEffect |= result.status == StepStatus::Applied;
        action.results.push_back(result);
        context.events.emplace_back(StepFinished{action.id, index, result});
    }
    return Error::None;
}

Error finishAction(Resolution& context,
                   Character& actor,
                   const PendingAction& action,
                   const CardDefinition& card)
{
    const bool lostTarget = std::ranges::any_of(action.results,
                                                [](const StepResult& step)
                                                {
                                                    return step.status == StepStatus::TargetLost;
                                                });
    if (lostTarget && !action.hasAppliedEffect && card.targetLoss != TargetLoss::Consume)
    {
        if (increase(actor.energy, action.reservedCost) != Error::None)
        {
            return Error::Overflow;
        }
        actor.hand.push_back(action.card);
        context.events.emplace_back(Refunded{action.id, action.card.id});
    }
    else if (card.exhaust || card.kind != ActionKind::Card)
    {
        actor.exhausted.push_back(action.card);
    }
    else
    {
        actor.discard.push_back(action.card);
    }
    return Error::None;
}
} // namespace

Error playCard(Resolution& context, Catalog cards, const Play& play)
{
    auto& state = context.state;
    auto actor = std::ranges::find(state.characters, play.source, &Character::id);
    if (actor == state.characters.end())
    {
        return Error::UnknownCharacter;
    }
    const auto item = std::ranges::find(actor->hand, play.card, &BattleCard::id);
    if (item == actor->hand.end())
    {
        return Error::CardNotInHand;
    }
    const auto& card = definitionFor(cards, item->definition);
    if (const auto error = validatePlay(state, *actor, card, play); error != Error::None)
    {
        return error;
    }
    if (state.nextAction == std::numeric_limits<std::uint64_t>::max())
    {
        return Error::Overflow;
    }
    PendingAction action{ActionId{state.nextAction++}, actor->id, *item, play.target, card.cost};
    actor->energy -= card.cost;
    actor->hand.erase(item);
    context.events.emplace_back(Played{action.id, actor->id, action.card.id});
    context.failedAction = action.id;
    if (const auto error = executeSteps(context, *actor, action, card); error != Error::None)
    {
        return error;
    }
    context.failedAction.reset();
    if (action.results.size() == card.steps.size())
    {
        return finishAction(context, *actor, action, card);
    }
    state.pending.push_back(std::move(action));
    return Error::None;
}

Error resolveQueue(Resolution& context, Catalog cards)
{
    auto& state = context.state;
    const auto key = [&](const PendingAction& action)
    {
        const int priority = definitionFor(cards, action.card.definition).priority;
        const auto actor = std::ranges::find(state.characters, action.source, &Character::id);
        const auto seat = static_cast<std::size_t>(actor - state.characters.begin());
        const auto count = state.characters.size();
        const auto distance = (seat + count - state.firstSeat) % count;
        // 先转宽再取负数，避免最小有符号优先级溢出。
        return std::tuple{-static_cast<std::int64_t>(priority), distance, action.id};
    };
    std::ranges::sort(state.pending, {}, key);
    for (auto& action : state.pending)
    {
        context.failedAction = action.id;
        auto& actor = *std::ranges::find(state.characters, action.source, &Character::id);
        const auto& card = definitionFor(cards, action.card.definition);
        if (const auto error = executeSteps(context, actor, action, card); error != Error::None)
        {
            return error;
        }
        if (const auto error = finishAction(context, actor, action, card); error != Error::None)
        {
            return error;
        }
    }
    state.pending.clear();
    context.failedAction.reset();
    return Error::None;
}
} // namespace milk::battle

#include "rules/Validation.hpp"

#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <set>
#include <type_traits>
#include <variant>

namespace milk::battle
{
namespace
{
bool validReaction(const ReactionRule& rule)
{
    if (rule.remaining < 0 || rule.amount <= 0 ||
        (rule.kind != ReactionKind::Counter && rule.kind != ReactionKind::Death))
    {
        return false;
    }
    if (rule.condition != Condition::Always && rule.condition != Condition::Damaged &&
        rule.condition != Condition::Wounded && rule.condition != Condition::Shielded)
    {
        return false;
    }
    // 反应者需要存活才能治疗自身或给自己加盾。
    switch (rule.effect)
    {
        case ReactionEffect::Damage:
        case ReactionEffect::Summon:
            return true;
        case ReactionEffect::Heal:
        case ReactionEffect::Shield:
            return rule.kind == ReactionKind::Counter;
    }
    return false;
}
} // namespace

bool validReactions(const Fighter& body)
{
    return body.reactions.size() <= 64 && std::ranges::all_of(body.reactions, validReaction);
}

bool delayed(const CardDefinition& card, std::size_t index)
{
    return std::holds_alternative<Attack>(card.steps[index]) ||
           (!card.rules.empty() && card.rules[index].timing == StepTiming::Delayed);
}

namespace
{
bool validBody(const Fighter& body)
{
    return validReactions(body) && body.health > 0 && body.health <= body.maxHealth &&
           body.defense >= 0 && body.block >= 0 && body.shields >= 0 && body.counterDamage >= 0 &&
           body.deathDamage >= 0 && body.reviveHealth >= 0 && body.reviveHealth <= body.maxHealth;
}

bool validStep(const CardDefinition& card, std::size_t index)
{
    const auto referencesAttack = [&](std::size_t from)
    {
        return from < index && std::holds_alternative<Attack>(card.steps[from]);
    };
    return std::visit(
        [&](const auto& effect)
        {
            using T = std::decay_t<decltype(effect)>;
            if constexpr (std::is_same_v<T, Attack>)
            {
                const std::set<EnemyId> unique(effect.order.begin(), effect.order.end());
                return effect.amount >= 0 && effect.hits > 0 &&
                       effect.batch >= BatchMode::PerWave && effect.batch <= BatchMode::Combined &&
                       effect.source >= SourcePolicy::RequireAlive &&
                       effect.source <= SourcePolicy::PersistAfterDeath &&
                       effect.order.size() <= 64 && unique.size() == effect.order.size() &&
                       (effect.target == Target::Selected || effect.target == Target::AllEnemies ||
                        effect.target == Target::RandomEnemy);
            }
            else if constexpr (std::is_same_v<T, Drain>)
            {
                return referencesAttack(effect.attackIndex);
            }
            else if constexpr (std::is_same_v<T, KillReward>)
            {
                return effect.amount > 0 && referencesAttack(effect.attackIndex);
            }
            else if constexpr (std::is_same_v<T, Draw> || std::is_same_v<T, Shield>)
            {
                return effect.count > 0;
            }
            else
            {
                return effect.amount > 0;
            }
        },
        card.steps[index]);
}

bool validRule(const CardDefinition& card, std::size_t index, bool queued)
{
    if (card.rules.empty())
    {
        return true;
    }
    const auto& rule = card.rules[index];
    if (rule.timing < StepTiming::Auto || rule.timing > StepTiming::Delayed ||
        (rule.timing == StepTiming::Immediate && (queued || delayed(card, index))))
    {
        return false;
    }
    if (rule.condition == Condition::Always || rule.condition == Condition::Wounded ||
        rule.condition == Condition::Shielded)
    {
        return rule.from == 0;
    }
    if (rule.from >= index)
    {
        return false;
    }
    const auto& from = card.steps[rule.from];
    switch (rule.condition)
    {
        case Condition::Applied:
            return true;
        case Condition::Damaged:
        case Condition::Killed:
        case Condition::TargetLost:
            return std::holds_alternative<Attack>(from);
        case Condition::Drawn:
            return std::holds_alternative<Draw>(from);
        case Condition::Restored:
            return std::holds_alternative<Heal>(from) || std::holds_alternative<Drain>(from);
        default:
            return false;
    }
}
} // namespace

bool validCard(const CardDefinition& card)
{
    if (card.cost < 0 || card.steps.empty() || card.kind < ActionKind::Card ||
        card.kind > ActionKind::Relic || card.targetLoss < TargetLoss::Refund ||
        card.targetLoss > TargetLoss::Retarget ||
        (!card.rules.empty() && card.rules.size() != card.steps.size()))
    {
        return false;
    }
    bool queued = false;
    for (std::size_t index = 0; index < card.steps.size(); ++index)
    {
        if (!validStep(card, index) || !validRule(card, index, queued))
        {
            return false;
        }
        queued |= delayed(card, index);
    }
    return true;
}

namespace
{
bool needsTarget(const CardDefinition& card)
{
    return std::ranges::any_of(card.steps,
                               [](const Step& step)
                               {
                                   const auto* attack = std::get_if<Attack>(&step);
                                   return attack && attack->target == Target::Selected;
                               });
}
} // namespace

Error validateSetup(const BattleSetup& setup)
{
    if (setup.firstSeat >= setup.characters.size() || setup.enemies.empty() || !setup.budget)
    {
        return Error::InvalidSetup;
    }
    std::set<DefinitionId> definitions;
    for (const auto& definition : setup.cards)
    {
        if (!definitions.insert(definition.id).second || !validCard(definition))
        {
            return Error::InvalidDefinition;
        }
    }
    std::set<EnemyId> enemies;
    for (const auto& enemy : setup.enemies)
    {
        if (!enemies.insert(enemy.id).second || !validBody(enemy.body) || enemy.attack < 0 ||
            enemy.species < Species::Mushroom || enemy.species > Species::Lantern ||
            (enemy.rainShield && isFlying(enemy.species)) ||
            (enemy.species == Species::Moth && enemy.attack > std::numeric_limits<int>::max() / 2))
        {
            return Error::InvalidSetup;
        }
    }
    std::set<CharacterId> characters;
    std::set<CardId> instances;
    for (const auto& actor : setup.characters)
    {
        if (!characters.insert(actor.id).second || !validBody(actor.body) || actor.energy < 0 ||
            actor.attackBonus < 0 || actor.energyPerTurn < 0 || actor.hasEnded ||
            actor.hasSkipped || actor.handSize < 0 || !actor.exhausted.empty() ||
            (actor.handSize > 0 &&
             (actor.drawPile.empty() || !actor.hand.empty() || !actor.discard.empty())))
        {
            return Error::InvalidSetup;
        }
        for (const auto* pile : {&actor.hand, &actor.drawPile, &actor.discard})
        {
            for (const auto& card : *pile)
            {
                if (!instances.insert(card.id).second || !definitions.contains(card.definition))
                {
                    return Error::InvalidSetup;
                }
            }
        }
    }
    return Error::None;
}

const CardDefinition& definitionFor(Catalog cards, DefinitionId id)
{
    // 入口验证了全部牌区。战斗期间只移动已有实例，目录保持只读。
    return *std::ranges::find(cards, id, &CardDefinition::id);
}

bool isFreeToChoose(const BattleState& state, const Character& actor)
{
    return actor.body.health > 0 && !actor.hasEnded && !actor.hasSkipped &&
           std::ranges::find(state.pending, actor.id, &PendingAction::source) ==
               state.pending.end();
}

Error validatePlay(const BattleState& state,
                   const Character& actor,
                   const CardDefinition& card,
                   const Play& command)
{
    if (!isFreeToChoose(state, actor))
    {
        return Error::NotAvailable;
    }
    if (actor.energy < card.cost)
    {
        return Error::InsufficientEnergy;
    }
    if (needsTarget(card) != command.target.has_value())
    {
        return Error::InvalidTarget;
    }
    if (command.target)
    {
        const auto enemy = std::ranges::find(state.enemies, *command.target, &Enemy::id);
        if (enemy == state.enemies.end() || enemy->body.health <= 0)
        {
            return Error::InvalidTarget;
        }
    }
    return Error::None;
}

bool hasLegalPlay(const BattleState& state, const Character& actor, Catalog cards)
{
    if (!isFreeToChoose(state, actor))
    {
        return false;
    }
    const auto target = std::ranges::find_if(state.enemies,
                                             [](const Enemy& enemy)
                                             {
                                                 return enemy.body.health > 0;
                                             });
    return std::ranges::any_of(actor.hand,
                               [&](const BattleCard& instance)
                               {
                                   const auto& card = definitionFor(cards, instance.definition);
                                   Play play{actor.id, instance.id};
                                   if (needsTarget(card) && target != state.enemies.end())
                                   {
                                       play.target = target->id;
                                   }
                                   return validatePlay(state, actor, card, play) == Error::None;
                               });
}
} // namespace milk::battle

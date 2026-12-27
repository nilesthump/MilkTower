#include "rules/Validation.hpp"

#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <type_traits>
#include <variant>

namespace milk::battle
{
namespace
{
bool validBody(const Fighter& body)
{
    return body.health > 0 && body.health <= body.maxHealth && body.defense >= 0 &&
           body.block >= 0 && body.shields >= 0 && body.counterDamage >= 0 &&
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
                return effect.amount >= 0 && effect.hits > 0 &&
                       (effect.target == Target::Selected || effect.target == Target::AllEnemies);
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

bool validCard(const CardDefinition& card)
{
    if (card.cost < 0 || card.steps.empty())
    {
        return false;
    }
    for (std::size_t index = 0; index < card.steps.size(); ++index)
    {
        if (!validStep(card, index))
        {
            return false;
        }
    }
    return true;
}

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
        if (!enemies.insert(enemy.id).second || !validBody(enemy.body) || enemy.attack < 0)
        {
            return Error::InvalidSetup;
        }
    }
    std::set<CharacterId> characters;
    std::set<CardId> instances;
    for (const auto& actor : setup.characters)
    {
        if (!characters.insert(actor.id).second || !validBody(actor.body) || actor.energy < 0 ||
            actor.energyPerTurn < 0 || actor.hasEnded || actor.hasSkipped || actor.handSize < 0 ||
            !actor.exhausted.empty() ||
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

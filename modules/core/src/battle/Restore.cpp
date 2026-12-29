#include "milk/core/Battle.hpp"

#include "rules/Validation.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <utility>

namespace milk::battle
{
namespace
{
bool validBody(const Fighter& f)
{
    return validReactions(f) && f.maxHealth > 0 && f.health >= 0 && f.health <= f.maxHealth &&
           f.defense >= 0 && f.block >= 0 && f.shields >= 0 && f.counterDamage >= 0 &&
           f.deathDamage >= 0 && f.reviveHealth >= 0 && f.reviveHealth <= f.maxHealth;
}

bool validProgress(const PendingAction& action, const CardDefinition& definition)
{
    if (action.reservedCost != definition.cost ||
        action.results.size() >= definition.steps.size() ||
        !delayed(definition, action.results.size()))
    {
        return false;
    }
    bool applied = false;
    for (std::size_t index = 0; index < action.results.size(); ++index)
    {
        // 待执行队列只能保存首个延迟步骤之前的完整即时段，延迟段整体提交。
        const auto& result = action.results[index];
        if (delayed(definition, index) ||
            (result.status != StepStatus::Applied &&
             result.status != StepStatus::ConditionFailed) ||
            result.healthLoss < 0 || result.healthRestored < 0 || result.kills < 0)
        {
            return false;
        }
        applied |= result.status == StepStatus::Applied;
    }
    return applied == action.hasAppliedEffect;
}
} // namespace

std::variant<Battle, Error> Battle::restore(std::vector<CardDefinition> cards, BattleState state)
{
    if (state.firstSeat >= state.characters.size() || state.enemies.empty() || !state.turn ||
        !state.round || !state.window || !state.nextAction || state.phase < Phase::Choosing ||
        state.phase > Phase::Finished || state.outcome < Outcome::Ongoing ||
        state.outcome > Outcome::Defeat ||
        (state.phase == Phase::Finished) != (state.outcome != Outcome::Ongoing))
    {
        return Error::InvalidSetup;
    }
    std::set<DefinitionId> definitions;
    for (const auto& card : cards)
    {
        if (!validCard(card) || !definitions.insert(card.id).second)
        {
            return Error::InvalidDefinition;
        }
    }
    std::set<EnemyId> enemies;
    for (const auto& enemy : state.enemies)
    {
        if (!enemies.insert(enemy.id).second || !validBody(enemy.body) || enemy.attack < 0 ||
            enemy.species < Species::Mushroom || enemy.species > Species::Lantern ||
            (enemy.rainShield && isFlying(enemy.species)) ||
            (enemy.species == Species::Moth && enemy.attack > std::numeric_limits<int>::max() / 2))
        {
            return Error::InvalidSetup;
        }
    }
    std::set<CharacterId> heroes;
    std::set<CardId> instances;
    for (const auto& actor : state.characters)
    {
        if (!heroes.insert(actor.id).second || !validBody(actor.body) || actor.energy < 0 ||
            actor.attackBonus < 0 || actor.energyPerTurn < 0 || actor.handSize < 0)
        {
            return Error::InvalidSetup;
        }
        for (const auto* zone : {&actor.hand, &actor.drawPile, &actor.discard, &actor.exhausted})
        {
            for (const auto& card : *zone)
            {
                if (!instances.insert(card.id).second ||
                    std::ranges::find(cards, card.definition, &CardDefinition::id) == cards.end())
                {
                    return Error::InvalidDefinition;
                }
            }
        }
    }
    std::set<CharacterId> registered;
    std::set<ActionId> actions;
    for (const auto& action : state.pending)
    {
        const auto def = std::ranges::find(cards, action.card.definition, &CardDefinition::id);
        if (!heroes.contains(action.source) || !registered.insert(action.source).second ||
            !actions.insert(action.id).second ||
            static_cast<std::uint64_t>(action.id) >= state.nextAction ||
            !instances.insert(action.card.id).second || def == cards.end() ||
            (action.target && !enemies.contains(*action.target)) || !validProgress(action, *def))
        {
            return Error::InvalidSetup;
        }
    }
    Battle result({std::move(cards), {}, {}});
    result.mState = std::move(state);
    return result;
}
} // namespace milk::battle

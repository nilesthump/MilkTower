#pragma once

#include "milk/core/BattleTypes.hpp"

#include <span>

namespace milk::battle
{
using Catalog = std::span<const CardDefinition>;

bool validReactions(const Fighter& body);
bool validCard(const CardDefinition& card);
bool delayed(const CardDefinition& card, std::size_t index);
Error validateSetup(const BattleSetup& setup);
const CardDefinition& definitionFor(Catalog cards, DefinitionId id);
Error validatePlay(const BattleState& state,
                   const Character& actor,
                   const CardDefinition& card,
                   const Play& command);
bool isFreeToChoose(const BattleState& state, const Character& actor);
bool hasLegalPlay(const BattleState& state, const Character& actor, Catalog cards);
} // namespace milk::battle

#pragma once

#include "battle/Resolution.hpp"
#include "milk/core/BattleTypes.hpp"
#include "rules/Validation.hpp"

namespace milk::battle
{
Error playCard(Resolution& context, Catalog cards, const Play& play);
Error resolveQueue(Resolution& context, Catalog cards);
void drawCards(Character& actor, int count);
} // namespace milk::battle

#pragma once

#include "milk/core/BattleTypes.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace milk::battle
{
// 整轮共用预算。两种入口都只写候选状态，调用方遇错须丢弃本段状态和事件。
struct Resolution
{
    BattleState& state;
    Events& events;
    std::size_t remaining;
    std::vector<UnitId> failureChain{};
    std::optional<std::size_t> failedStep{};
    std::optional<ActionId> failedAction{};
};

[[nodiscard]] Error resolveAttack(Resolution& context,
                                  CharacterId source,
                                  std::optional<EnemyId> target,
                                  const Attack& attack,
                                  StepResult& result,
                                  TargetLoss targetLoss,
                                  int firstWaveBonus);

[[nodiscard]] Error
resolveEnemyAttack(Resolution& context, EnemyId source, CharacterId target, int amount);
} // namespace milk::battle

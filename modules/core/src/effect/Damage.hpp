#pragma once

#include "milk/core/BattleTypes.hpp"

namespace milk::battle
{
struct HitResult
{
    int healthLost = 0;
    int blockSpent = 0;
    bool consumedShield = false;
};

// 只修改单个存活目标的候选状态。是否产生反应、是否致死由批次调度器处理。
[[nodiscard]] HitResult applyDamage(Fighter& target, int amount);
} // namespace milk::battle

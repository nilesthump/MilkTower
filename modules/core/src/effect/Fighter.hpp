#pragma once

#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace milk::battle
{
inline Error increase(int& value, int amount)
{
    if (amount > std::numeric_limits<int>::max() - value)
    {
        return Error::Overflow;
    }
    value += amount;
    return Error::None;
}

inline int applyHeal(Fighter& body, std::int64_t amount)
{
    const int restored =
        static_cast<int>(std::min<std::int64_t>(body.maxHealth - body.health, amount));
    body.health += restored;
    return restored;
}

inline Error applyShield(Fighter& body, Shield shield)
{
    return increase(body.shields, shield.count);
}

// 仅处理无需步骤结果或命中事件的条件。
inline bool fighterCondition(Condition condition, const Fighter& body)
{
    switch (condition)
    {
        case Condition::Always:
            return true;
        case Condition::Wounded:
            return body.health < body.maxHealth;
        case Condition::Shielded:
            return body.shields > 0;
        default:
            return false;
    }
}
} // namespace milk::battle

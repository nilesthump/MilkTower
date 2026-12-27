#include "effect/Damage.hpp"

#include <algorithm>

namespace milk::battle
{
HitResult applyDamage(Fighter& target, int amount)
{
    // 持续防御每段都生效，已完全抵消的命中不消耗护盾或点数格挡。
    if (amount <= target.defense)
    {
        return {};
    }
    if (target.shields > 0)
    {
        --target.shields;
        return {.consumedShield = true};
    }

    const int incoming = amount - target.defense;
    const int absorbed = std::min(incoming, target.block);
    const int lost = std::min(incoming - absorbed, target.health);
    target.block -= absorbed;
    target.health -= lost;
    return {.healthLost = lost, .blockSpent = absorbed};
}
} // namespace milk::battle

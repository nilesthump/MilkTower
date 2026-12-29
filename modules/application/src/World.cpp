#include "milk/application/World.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace milk::application
{
std::uint32_t rainRemaining(const WorldRules& rules, std::uint32_t floor, std::size_t completed)
{
    if (completed >= rules.rainSteps ||
        std::ranges::find(rules.wetlands, floor) == rules.wetlands.end())
    {
        return 0;
    }
    return rules.rainSteps - static_cast<std::uint32_t>(completed);
}

int scaledStat(int base, int perFloor, std::uint32_t floor, int scalePercent)
{
    if (base < 0 || perFloor < 0 || perFloor > 100 || !floor || floor > 64 || scalePercent < 0)
    {
        return -1;
    }
    // 先校验乘积上界，再按一个分母取整，以免多角色下先取整把误差一并放大。
    constexpr std::int64_t kDivisor = 10000;
    constexpr auto kLimit = std::numeric_limits<int>::max() * kDivisor;
    const auto growth = 100 + static_cast<std::int64_t>(floor - 1) * perFloor;
    const auto factor = growth * scalePercent;
    if (factor && base > kLimit / factor)
    {
        return -1;
    }
    return static_cast<int>((base * factor + kDivisor - 1) / kDivisor);
}
} // namespace milk::application

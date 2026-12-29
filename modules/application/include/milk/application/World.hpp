#pragma once

#include "milk/core/BattleTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace milk::application
{
/// 外层楼层复用同一份层内路线模板。单层默认值沿用旧地图。
struct WorldRules
{
    std::uint32_t floors = 1;
    std::vector<std::uint32_t> bossFloors{1};
    std::uint32_t treasureWeight = 1;
    std::uint32_t storyWeight = 1;
    std::uint32_t shopWeight = 1;
    int healthGrowth = 8;
    int attackGrowth = 5;
    int bossHealthGrowth = 6;
    int bossAttackGrowth = 4;
    std::uint32_t rainSteps = 0;
    int rainHeal = 0;
    std::vector<std::uint32_t> wetlands{};
    std::vector<battle::Species> mushrooms{};
    std::vector<battle::Species> bats{};
};

/// completed 为当前楼层已经完成的节点数。活动节点在完成前仍受本次天气影响。
[[nodiscard]] std::uint32_t
rainRemaining(const WorldRules& rules, std::uint32_t floor, std::size_t completed);

/// 按基础值、整层累计百分比、队伍总百分比统一向上取整。非法或溢出返回 -1。
[[nodiscard]] int scaledStat(int base, int perFloor, std::uint32_t floor, int scalePercent);
} // namespace milk::application

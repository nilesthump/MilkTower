#pragma once

#include "milk/application/World.hpp"
#include "milk/core/BattleTypes.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace milk::worldfile
{
using Json = nlohmann::json;

inline battle::Species species(const Json& value)
{
    using battle::Species;
    if (value == "mushroom")
    {
        return Species::Mushroom;
    }
    if (value == "bat")
    {
        return Species::Bat;
    }
    if (value == "king")
    {
        return Species::King;
    }
    if (value == "beetle")
    {
        return Species::Beetle;
    }
    if (value == "moth")
    {
        return Species::Moth;
    }
    if (value == "lantern")
    {
        return Species::Lantern;
    }
    throw std::invalid_argument("未知怪物种类 " + value.dump());
}

inline std::uint32_t count(const Json& item, std::uint32_t minimum, std::uint32_t maximum)
{
    if (!item.is_number_integer() || item.get<std::uint64_t>() < minimum ||
        item.get<std::uint64_t>() > maximum)
    {
        throw std::invalid_argument("楼层或成长配置超出范围");
    }
    return item.get<std::uint32_t>();
}

inline std::vector<std::uint32_t> floors(const Json& items, std::uint32_t maximum)
{
    if (!items.is_array() || items.size() > maximum)
    {
        throw std::invalid_argument("楼层清单无效");
    }
    std::vector<std::uint32_t> list;
    for (const auto& item : items)
    {
        const auto floor = count(item, 1, maximum);
        if (!list.empty() && floor <= list.back())
        {
            throw std::invalid_argument("楼层必须按升序列出且不能重复");
        }
        list.push_back(floor);
    }
    return list;
}

inline std::vector<battle::Species> roster(const Json& items, std::uint32_t size)
{
    if (!items.is_array() || items.size() != size)
    {
        throw std::invalid_argument("需要逐层指定怪物种类");
    }
    std::vector<battle::Species> result;
    for (const auto& item : items)
    {
        const auto type = species(item);
        if (type == battle::Species::King)
        {
            throw std::invalid_argument("普通怪物栏不可放入首领");
        }
        result.push_back(type);
    }
    return result;
}

/// 所有字段均为必填，缺少字段由 at 拒绝。限制同时存在多余字段的配置。
inline application::WorldRules read(const Json& item)
{
    if (!item.is_object() || item.size() != 14)
    {
        throw std::invalid_argument("爬塔规则必须完整，不能含未知字段");
    }
    application::WorldRules result;
    result.floors = count(item.at("floors"), 2, 64);
    result.bossFloors = floors(item.at("bossFloors"), result.floors);
    if (result.bossFloors.empty() || result.bossFloors.back() != result.floors)
    {
        throw std::invalid_argument("末层必须有首领");
    }
    result.treasureWeight = count(item.at("treasureWeight"), 0, 10000);
    result.storyWeight = count(item.at("storyWeight"), 0, 10000);
    result.shopWeight = count(item.at("shopWeight"), 0, 10000);
    if (!result.treasureWeight && !result.storyWeight && !result.shopWeight)
    {
        throw std::invalid_argument("至少一种层底节点的权重必须大于零");
    }
    result.healthGrowth = static_cast<int>(count(item.at("healthGrowth"), 0, 100));
    result.attackGrowth = static_cast<int>(count(item.at("attackGrowth"), 0, 100));
    result.bossHealthGrowth = static_cast<int>(count(item.at("bossHealthGrowth"), 0, 100));
    result.bossAttackGrowth = static_cast<int>(count(item.at("bossAttackGrowth"), 0, 100));
    result.rainSteps = count(item.at("rainSteps"), 0, 5);
    result.rainHeal = static_cast<int>(count(item.at("rainHeal"), 0, 10000));
    result.wetlands = floors(item.at("wetlands"), result.floors);
    result.mushrooms = roster(item.at("mushrooms"), result.floors);
    result.bats = roster(item.at("bats"), result.floors);
    return result;
}
} // namespace milk::worldfile

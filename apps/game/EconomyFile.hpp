#pragma once

#include "milk/application/Economy.hpp"
#include "milk/application/Run.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <stdexcept>

namespace milk::game
{
inline std::uint32_t economyValue(const nlohmann::json& field, std::uint32_t min, std::uint32_t max)
{
    if (!field.is_number_integer() || field.get<std::uint64_t>() < min ||
        field.get<std::uint64_t>() > max)
    {
        throw std::invalid_argument("经济配置数值越界");
    }
    return field.get<std::uint32_t>();
}

inline application::EconomyRules readEconomy(const nlohmann::json& item)
{
    if (!item.is_object() || item.size() != 4)
    {
        throw std::invalid_argument("经济规则需要战斗收入、首领收入、移牌价格、初始背包容量");
    }
    return {true,
            static_cast<int>(economyValue(item.at("battleGold"), 1, 10000)),
            static_cast<int>(economyValue(item.at("bossGold"), 1, 10000)),
            static_cast<int>(economyValue(item.at("removePrice"), 1, 10000)),
            economyValue(item.at("capacity"), 1, 32)};
}

inline void readStyle(const nlohmann::json& item, application::Loadout& kit)
{
    if (!item.contains("id") && !item.contains("avatar") && !item.contains("bonusGold"))
    {
        return;
    }
    kit.id = economyValue(item.at("id"), 1, UINT32_MAX);
    kit.avatar = economyValue(item.at("avatar"), 0, 4);
    kit.bonusGold = item.contains("bonusGold")
                        ? static_cast<int>(economyValue(item.at("bonusGold"), 0, 10000))
                        : 0;
    if (kit.deck.size() != 25)
    {
        throw std::invalid_argument("流派起始牌组需要 25 张牌");
    }
}
} // namespace milk::game

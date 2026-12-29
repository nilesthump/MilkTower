#pragma once

#include "milk/core/BattleTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace milk::application
{
class Run;
struct RunSetup;
struct Loadout;

/// 旧规则不启用本组机制，仍从原有角色和队伍余额恢复。
struct EconomyRules
{
    bool enabled = false;
    int battleGold = 0;
    int bossGold = 0;
    int removePrice = 0;
    std::size_t capacity = 0;
};

/// 战位拥有装备和宝物。已移除牌号仍占用原有序号，不能再给新牌使用。
struct Inventory
{
    std::uint32_t weapon = 0;
    std::vector<std::uint32_t> bag{};
    std::vector<std::uint32_t> treasures{};
    std::vector<battle::CardId> removed{};
};

struct Gear
{
    std::uint32_t id;
    std::string_view name;
    int damage;
    int price;
};

enum class GearOffer
{
    Available,
    Unavailable,
    Locked,
    Purchased,
    Full,
    InsufficientGold
};

struct Treasure
{
    std::uint32_t id;
    std::string_view name;
    bool team;
    int shields;
    int energy;
};

enum class GoldReason
{
    Opening,
    Battle,
    Boss,
    Purchase,
    Story,
    Refresh,
    Removal,
    Transfer
};

/// 正数为收入，负数为支出。归属是本局稳定玩家编号，与控制者顺序分离。
struct GoldChange
{
    std::size_t player;
    int amount;
    int balance;
    GoldReason reason;
    bool operator==(const GoldChange&) const = default;
};

[[nodiscard]] std::span<const Gear> weapons();
[[nodiscard]] const Gear* gear(std::uint32_t id);
[[nodiscard]] const Treasure* treasure(std::uint32_t id);
[[nodiscard]] const Loadout* selectedLoadout(const RunSetup& setup, std::size_t seat);
[[nodiscard]] bool validateStyles(const RunSetup& setup);
[[nodiscard]] int openingBonus(const RunSetup& setup, std::size_t owner);
/// 当前独立选购按玩家统计的总价，包含未确认的草稿，不抵扣当次获得的金币。
[[nodiscard]] std::vector<std::int64_t> orderTotals(const Run& run);
[[nodiscard]] std::string_view goldReason(GoldReason reason);
} // namespace milk::application

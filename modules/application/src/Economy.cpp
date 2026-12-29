#include "milk/application/Economy.hpp"

#include "milk/application/Run.hpp"
#include "milk/core/Random.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace milk::application
{
namespace
{
constexpr std::array kWeapons{Gear{1, "银光短剑", 2, 8},
                              Gear{2, "月牙镰", 4, 12},
                              Gear{3, "晨星锤", 6, 16}};
constexpr std::array kTreasures{Treasure{1, "双心琥珀", true, 1, 0},
                                Treasure{2, "晨曦羽翼", false, 0, 1}};
constexpr std::size_t kHistoryLimit = 128;
constexpr int kGoldLimit = std::numeric_limits<int>::max();

// 每个战位在同一节点只会获得一件武器，编号跨层唯一。
std::uint32_t gearInstance(std::uint64_t completed, std::size_t seat, std::uint32_t type)
{
    return static_cast<std::uint32_t>((completed + 1) * 256 + seat * 4 + type);
}

bool validMapping(const std::vector<std::size_t>& ids, std::size_t size)
{
    return ids.size() == size && !ids.empty() && std::ranges::max(ids) < size &&
           std::set<std::size_t>(ids.begin(), ids.end()).size() == size;
}

bool validDeckHistory(const RunSetup& setup, std::size_t seat, const RunState& state)
{
    const auto* kit = selectedLoadout(setup, seat);
    const auto& initial = kit ? kit->deck : setup.deck;
    const auto& removed = state.inventory.removed;
    const auto issued = state.deck.size() + removed.size();
    if (state.deck.size() < std::min(initial.size(), static_cast<std::size_t>(setup.handSize)) ||
        issued < initial.size() || issued > std::numeric_limits<std::uint32_t>::max() / setup.seats)
    {
        return false;
    }
    std::set<battle::CardId> deleted(removed.begin(), removed.end());
    if (deleted.size() != removed.size())
    {
        return false;
    }
    auto live = state.deck.begin();
    for (std::size_t index = 0; index < issued; ++index)
    {
        const auto id = static_cast<battle::CardId>(index * setup.seats + seat + 1);
        if (deleted.erase(id))
        {
            continue;
        }
        if (live == state.deck.end() || live->id != id ||
            (index < initial.size() && live->definition != initial[index]))
        {
            return false;
        }
        ++live;
    }
    return live == state.deck.end() && deleted.empty();
}

// 只保存最近一段明细。倒序核对每个钱包，已截断的历史无需从零重算。
bool validLedger(std::vector<int> balances, const std::vector<GoldChange>& history)
{
    if (history.size() > kHistoryLimit || std::ranges::any_of(balances,
                                                              [](int n)
                                                              {
                                                                  return n < 0;
                                                              }))
    {
        return false;
    }
    for (auto it = history.rbegin(); it != history.rend(); ++it)
    {
        if (it->player >= balances.size() || it->balance != balances[it->player] ||
            it->reason < GoldReason::Opening || it->reason > GoldReason::Transfer)
        {
            return false;
        }
        const auto previous = static_cast<std::int64_t>(it->balance) - it->amount;
        if (previous < 0 || previous > kGoldLimit ||
            (it->reason == GoldReason::Opening && previous != 0))
        {
            return false;
        }
        balances[it->player] = static_cast<int>(previous);
    }
    return history.size() == kHistoryLimit || std::ranges::all_of(balances,
                                                                  [](int n)
                                                                  {
                                                                      return n == 0;
                                                                  });
}
} // namespace

std::span<const Gear> weapons()
{
    return kWeapons;
}

const Gear* gear(std::uint32_t id)
{
    // 低两位为武器定义，其他位记录掉落节点代次与战位，重复掉落也能单独弃置。
    const auto found = std::ranges::find(kWeapons, id % 4U, &Gear::id);
    return found == kWeapons.end() ? nullptr : &*found;
}

const Treasure* treasure(std::uint32_t id)
{
    const auto found = std::ranges::find(kTreasures, id, &Treasure::id);
    return found == kTreasures.end() ? nullptr : &*found;
}

std::string_view goldReason(GoldReason reason)
{
    switch (reason)
    {
        case GoldReason::Opening:
            return "开局";
        case GoldReason::Battle:
            return "战斗胜利";
        case GoldReason::Boss:
            return "首领胜利";
        case GoldReason::Purchase:
            return "商店";
        case GoldReason::Story:
            return "事件";
        case GoldReason::Refresh:
            return "刷新";
        case GoldReason::Removal:
            return "移除卡牌";
        case GoldReason::Transfer:
            return "赠送";
    }
    return {};
}

const Loadout* selectedLoadout(const RunSetup& setup, std::size_t seat)
{
    if (setup.loadouts.empty() || seat >= setup.avatars.size())
    {
        return nullptr;
    }
    const auto avatar = setup.avatars[seat];
    if (!setup.economy.enabled)
    {
        return avatar < setup.loadouts.size() ? &setup.loadouts[avatar] : nullptr;
    }
    // 未指定时按最小合法标识预选，同一份内容重排后仍得到同一结果。
    const Loadout* result = nullptr;
    for (const auto& kit : setup.loadouts)
    {
        if (kit.avatar != avatar)
        {
            continue;
        }
        if (!setup.styles.empty())
        {
            if (seat < setup.styles.size() && setup.styles[seat] == kit.id)
            {
                return &kit;
            }
        }
        else if (!result || kit.id < result->id)
        {
            result = &kit;
        }
    }
    return result;
}

bool validateStyles(const RunSetup& setup)
{
    const auto& rules = setup.economy;
    if (!rules.enabled)
    {
        return setup.styles.empty();
    }
    if (rules.capacity == 0 || rules.capacity > 32 || rules.battleGold <= 0 ||
        rules.bossGold <= 0 || rules.removePrice <= 0 || setup.mode.teamGold ||
        setup.mode.transfers.deposit || setup.mode.transfers.withdraw ||
        setup.mode.startingGold < 0 || setup.energy == std::numeric_limits<int>::max() ||
        setup.avatars.size() != setup.seats)
    {
        return false;
    }
    if (setup.loadouts.empty())
    {
        return setup.styles.empty();
    }
    std::set<std::uint32_t> ids;
    std::set<std::size_t> avatars;
    for (const auto& kit : setup.loadouts)
    {
        if (!kit.id || !ids.insert(kit.id).second || kit.bonusGold < 0 ||
            kit.bonusGold > kGoldLimit - setup.mode.startingGold)
        {
            return false;
        }
        avatars.insert(kit.avatar);
    }
    if (setup.styles.size() != setup.seats || setup.mode.avatarCount > avatars.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < setup.mode.avatarCount; ++i)
    {
        if (!avatars.contains(i))
        {
            return false;
        }
    }
    for (std::size_t i = 0; i < setup.seats; ++i)
    {
        if (!selectedLoadout(setup, i))
        {
            return false;
        }
    }
    return true;
}

int openingBonus(const RunSetup& setup, std::size_t owner)
{
    int amount = 0;
    for (std::size_t i = 0; i < setup.controllers.size(); ++i)
    {
        if (const auto* kit = selectedLoadout(setup, i); kit && setup.controllers[i] == owner)
        {
            amount = std::max(amount, kit->bonusGold);
        }
    }
    return amount;
}

void Run::initEconomy()
{
    if (!economy().enabled)
    {
        return;
    }
    mWallets.assign(mSetup.mode.maxParticipants, 0);
    mPlayerIds.resize(mWallets.size());
    std::iota(mPlayerIds.begin(), mPlayerIds.end(), std::size_t{0});
    for (std::size_t i = 0; i < mWallets.size(); ++i)
    {
        if (std::ranges::find(controllers(), i) != controllers().end())
        {
            changeGold(i, mSetup.mode.startingGold + openingBonus(mSetup, i), GoldReason::Opening);
        }
    }
}

const EconomyRules& Run::economy() const
{
    return mSetup.economy;
}

const std::vector<int>& Run::wallets() const
{
    return mWallets;
}

const std::vector<std::size_t>& Run::playerIds() const
{
    return mPlayerIds;
}

std::size_t Run::playerId(std::size_t seat) const
{
    const auto owner = controllers().at(seat);
    return economy().enabled ? mPlayerIds.at(owner) : owner;
}

int Run::balance(std::size_t seat) const
{
    return economy().enabled ? mWallets.at(playerId(seat)) : state(seat).gold;
}

const std::vector<GoldChange>& Run::ledger() const
{
    return mLedger;
}

const Loadout* Run::loadout(std::size_t seat) const
{
    return selectedLoadout(mSetup, seat);
}

const std::vector<std::uint32_t>& Run::styles() const
{
    return mSetup.styles;
}

bool Run::bindPlayers(std::vector<std::size_t> ids)
{
    if (ids == mPlayerIds)
    {
        return true;
    }
    if (!economy().enabled || !validMapping(ids, mWallets.size()) ||
        mControlVersion == std::numeric_limits<std::uint64_t>::max())
    {
        return false;
    }
    mPlayerIds = std::move(ids);
    ++mControlVersion;
    mConflict = false;
    const bool voting = state().phase == RunPhase::Story && findNode(state().path.back())->decision;
    for (auto& player : mStates)
    {
        player.routeVote.reset();
        player.confirmed = false;
        if (voting)
        {
            player.option.reset();
        }
    }
    return true;
}

void Run::changeGold(std::size_t player, int amount, GoldReason reason)
{
    auto& wallet = mWallets[player];
    wallet += amount;
    if (mLedger.size() == kHistoryLimit)
    {
        mLedger.erase(mLedger.begin());
    }
    mLedger.push_back({player, amount, wallet, reason});
}

void Run::victoryIncome(bool boss)
{
    if (!economy().enabled)
    {
        return;
    }
    // 战斗胜利时结算一次，后续选牌、跳过和恢复奖励界面均不重发。
    const auto amount = boss ? economy().bossGold : economy().battleGold;
    std::set<std::size_t> paid;
    const auto& node = *findNode(state().path.back());
    std::uint64_t cursor = node.seed ^ 0x47656172ULL;
    for (std::size_t i = 0; i < seats(); ++i)
    {
        const auto id = playerId(i);
        if (paid.insert(id).second)
        {
            changeGold(id,
                       std::min(kGoldLimit - mWallets[id], amount),
                       boss ? GoldReason::Boss : GoldReason::Battle);
        }
        auto& bag = mStates[i].inventory.bag;
        const auto type = kWeapons[random::index(kWeapons.size(), cursor)].id;
        bag.push_back(gearInstance(completed(), i, type));
    }
}

void Run::grantTreasure(const Node& node)
{
    if (!economy().enabled)
    {
        return;
    }
    std::uint64_t cursor = node.seed ^ 0x5472656173757265ULL;
    std::vector<std::uint32_t> available;
    for (const auto& item : kTreasures)
    {
        const bool held =
            std::ranges::any_of(mStates,
                                [&](const auto& player)
                                {
                                    const auto& items = player.inventory.treasures;
                                    return std::ranges::find(items, item.id) != items.end();
                                });
        if (!held)
        {
            available.push_back(item.id);
        }
    }
    if (!available.empty())
    {
        const auto owner = random::index(seats(), cursor);
        const auto id = available[random::index(available.size(), cursor)];
        mStates[owner].inventory.treasures.push_back(id);
    }
}

bool Run::hasOverflow() const
{
    return economy().enabled &&
           std::ranges::any_of(mStates,
                               [&](const auto& player)
                               {
                                   return player.inventory.bag.size() > economy().capacity;
                               });
}

GearOffer Run::gearOffer(std::size_t seat, std::uint32_t definition) const
{
    const auto* weapon = gear(definition);
    if (!economy().enabled || seat >= seats() || state().phase != RunPhase::Shop || !weapon ||
        weapon->id != definition)
    {
        return GearOffer::Unavailable;
    }
    if (std::ranges::any_of(mStates, &RunState::confirmed))
    {
        return GearOffer::Locked;
    }
    const auto& bag = state(seat).inventory.bag;
    // 商店内禁止换装和弃置。本店发出的实例始终留在背包，刷新或接管不会重置限购。
    if (std::ranges::any_of(bag,
                            [this](std::uint32_t item)
                            {
                                return item / 256U == completed() + 1;
                            }))
    {
        return GearOffer::Purchased;
    }
    if (bag.size() >= economy().capacity)
    {
        return GearOffer::Full;
    }
    return balance(seat) < weapon->price ? GearOffer::InsufficientGold : GearOffer::Available;
}

bool Run::buyGear(std::size_t seat, std::uint32_t definition)
{
    if (gearOffer(seat, definition) != GearOffer::Available)
    {
        return false;
    }
    mStates[seat].inventory.bag.push_back(gearInstance(completed(), seat, definition));
    changeGold(playerId(seat), -gear(definition)->price, GoldReason::Purchase);
    mConflict = false;
    return true;
}

bool Run::equip(std::size_t seat, std::uint32_t item)
{
    if (!economy().enabled || seat >= seats() || state().phase != RunPhase::Map ||
        std::ranges::any_of(mStates,
                            [](const auto& p)
                            {
                                return p.routeVote.has_value();
                            }))
    {
        return false;
    }
    auto& inventory = mStates[seat].inventory;
    if (inventory.bag.size() > economy().capacity || inventory.weapon == item)
    {
        return false;
    }
    if (item)
    {
        const auto found = std::ranges::find(inventory.bag, item);
        if (found == inventory.bag.end())
        {
            return false;
        }
        inventory.bag.erase(found);
    }
    if (inventory.weapon)
    {
        inventory.bag.push_back(inventory.weapon);
    }
    inventory.weapon = item;
    return true;
}

bool Run::discardGear(std::size_t seat, std::uint32_t item)
{
    if (!economy().enabled || seat >= seats() || state().phase != RunPhase::Map ||
        std::ranges::any_of(mStates,
                            [](const auto& p)
                            {
                                return p.routeVote.has_value();
                            }))
    {
        return false;
    }
    auto& bag = mStates[seat].inventory.bag;
    const auto found = std::ranges::find(bag, item);
    if (found == bag.end())
    {
        return false;
    }
    bag.erase(found);
    return true;
}

bool Run::removeCard(std::size_t seat, battle::CardId id)
{
    if (!economy().enabled || seat >= seats() || state().phase != RunPhase::Map ||
        std::ranges::any_of(mStates,
                            [](const auto& p)
                            {
                                return p.routeVote.has_value();
                            }) ||
        balance(seat) < economy().removePrice)
    {
        return false;
    }
    auto& player = mStates[seat];
    auto& deck = player.deck;
    const auto found = std::ranges::find(deck, id, &battle::BattleCard::id);
    if (found == deck.end() || deck.size() <= static_cast<std::size_t>(mSetup.handSize))
    {
        return false;
    }
    // 即使存在同名卡牌，重复请求也不能删除第二份或再次扣款。
    player.inventory.removed.push_back(id);
    deck.erase(found);
    changeGold(playerId(seat), -economy().removePrice, GoldReason::Removal);
    return true;
}

int Run::attackBonus(std::size_t seat) const
{
    const auto* equipped = gear(state(seat).inventory.weapon);
    return equipped ? equipped->damage : 0;
}

int Run::openingShields(std::size_t seat) const
{
    int shields = 0;
    for (std::size_t owner = 0; owner < seats(); ++owner)
    {
        for (const auto id : state(owner).inventory.treasures)
        {
            if (const auto* t = treasure(id); t && (t->team || seat == owner))
            {
                shields += t->shields;
            }
        }
    }
    return shields;
}

int Run::openingEnergy(std::size_t seat) const
{
    int energy = 0;
    for (std::size_t owner = 0; owner < seats(); ++owner)
    {
        for (const auto id : state(owner).inventory.treasures)
        {
            if (const auto* t = treasure(id); t && (t->team || seat == owner))
            {
                energy += t->energy;
            }
        }
    }
    return energy;
}

bool Run::validEconomy() const
{
    if (!validateStyles(mSetup))
    {
        return false;
    }
    if (!economy().enabled)
    {
        return mWallets.empty() && mPlayerIds.empty() && mLedger.empty() &&
               std::ranges::all_of(mStates,
                                   [](const auto& p)
                                   {
                                       const auto& v = p.inventory;
                                       return !v.weapon && v.bag.empty() && v.treasures.empty() &&
                                              v.removed.empty();
                                   });
    }
    if (mTeamGold || mWallets.size() != mSetup.mode.maxParticipants ||
        !validMapping(mPlayerIds, mWallets.size()) || !validLedger(mWallets, mLedger))
    {
        return false;
    }
    if (hasOverflow() && ((state().phase != RunPhase::Map && state().phase != RunPhase::Reward) ||
                          std::ranges::any_of(mStates,
                                              [](const auto& p)
                                              {
                                                  return p.routeVote.has_value();
                                              })))
    {
        return false;
    }
    std::set<std::uint32_t> unique;
    for (std::size_t i = 0; i < seats(); ++i)
    {
        const auto& player = state(i);
        const auto& bag = player.inventory;
        std::set<std::uint32_t> drops;
        const auto validGear = [&](std::uint32_t item)
        {
            const auto source = item / 256U;
            const bool pending =
                state().phase == RunPhase::Reward || state().phase == RunPhase::Shop;
            const auto maxSource = completed() + (pending ? 1U : 0U);
            return gear(item) && source && source <= maxSource && (item % 256U) / 4U == i &&
                   drops.insert(source).second;
        };
        if (player.gold || !validDeckHistory(mSetup, i, player) ||
            (bag.weapon && (bag.weapon / 256U > completed() || !validGear(bag.weapon))) ||
            bag.bag.size() > economy().capacity + 1 || !std::ranges::all_of(bag.bag, validGear))
        {
            return false;
        }
        for (const auto id : bag.treasures)
        {
            if (!treasure(id) || !unique.insert(id).second)
            {
                return false;
            }
        }
    }
    return true;
}
} // namespace milk::application

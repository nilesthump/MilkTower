#include "milk/viewmodel/Game.hpp"

#include "ScreenParts.hpp"

#include "milk/application/Economy.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace milk::viewmodel
{
namespace
{
using namespace ui;
using application::gear;
using application::Run;
using application::treasure;
using std::to_string;

std::string character(const Run& run, std::size_t seat)
{
    return to_string(seat + 1) + "  " + kHeroes[run.avatars()[seat]].name;
}

void drawOwners(Screen& s, const Run& run, std::size_t seat, std::size_t owner)
{
    const int stride = 212;
    int x = 640 - stride * static_cast<int>(run.seats()) / 2;
    for (std::size_t i = 0; i < run.seats(); ++i, x += stride)
    {
        const auto name = character(run, i);
        const auto excess = run.state(i).inventory.bag.size() > run.economy().capacity;
        const Rect bounds{x + 6, 108, 200, 56};
        if (run.controllers()[i] == owner)
        {
            button(s,
                   bounds,
                   name + (excess ? "  满" : ""),
                   Action::SelectOwner,
                   excess ? kRose : (seat == i ? kMint : kBlue),
                   static_cast<std::uint32_t>(i));
        }
        else
        {
            text(s, bounds, name + "  队友", 20, kLilac);
        }
    }
}

void drawTreasureList(Screen& s, const Run& run, std::uint32_t selected)
{
    panel(s, {96, 131, 464, 446}, kBlue, kBorder);
    panel(s, {580, 131, 600, 446}, kBlue, kBorder);
    text(s, {110, 157, 436, 46}, "本局收集", 26, kPaper);
    int count = 0;
    const application::Treasure* detail = nullptr;
    std::size_t holder = 0;
    for (std::size_t i = 0; i < run.seats(); ++i)
    {
        for (const auto id : run.state(i).inventory.treasures)
        {
            const auto* item = treasure(id);
            if (!item)
            {
                continue;
            }
            const int x = 158 + count * 184;
            const Rect tile{x, 252, 154, 154};
            panel(s, tile, kInk, selected == id ? kGold : kBorder);
            sprite(s, {x + 25, 277, 104, 104}, item->id == 1 ? "heart" : "star");
            s.buttons.push_back({tile, Action::SelectItem, id});
            if (selected == id)
            {
                detail = item;
                holder = i;
            }
            ++count;
        }
    }
    text(s, {110, 470, 435, 42}, count ? "点击图标查看详情" : "尚未收集宝物", 22, kLilac);
    if (!detail)
    {
        text(s, {600, 300, 560, 48}, "宝物在本局中自动生效", 25, kMint);
        text(s, {600, 362, 560, 40}, "宝匣和中途首领会提供宝物。", 21, kLilac);
        return;
    }
    text(s, {600, 175, 560, 55}, std::string(detail->name), 34, kGold);
    text(s, {600, 262, 560, 42}, "持有者    " + character(run, holder), 24);
    const auto recipients = detail->team ? "全队所有角色" : "仅持有者";
    text(s, {600, 310, 560, 42}, std::string("生效范围    ") + recipients, 23, kMint);
    const auto effect = detail->shields ? "各获得 " + to_string(detail->shields) + " 层护盾"
                                        : "获得 " + to_string(detail->energy) + " 点能量";
    text(s, {600, 394, 560, 52}, "每场战斗开始时，" + effect + "。", 23);
    text(s, {600, 486, 560, 42}, "本局有效，跨层保留。", 21, kLilac);
}

void drawBag(Screen& s,
             const Run& run,
             std::size_t seat,
             std::uint32_t selected,
             std::size_t page,
             bool locked)
{
    const auto& inventory = run.state(seat).inventory;
    const auto& bag = inventory.bag;
    const auto capacity = run.economy().capacity;
    const bool overflow = bag.size() > capacity;
    const auto* worn = gear(inventory.weapon);
    const auto accent = kDeckTints[run.avatars()[seat]];
    panel(s, {91, 187, 302, 411}, kBlue, accent);
    panel(s, {410, 187, 352, 411}, kBlue, kBorder);
    panel(s, {779, 187, 410, 411}, kBlue, kBorder);
    text(s, {100, 202, 284, 39}, character(run, seat) + "  ·  武器", 22, accent);
    sprite(s, {158, 250, 167, 167}, kHeroes[run.avatars()[seat]].sprite);
    text(s, {100, 424, 284, 37}, worn ? std::string(worn->name) : "未装备", 24, kPaper);
    text(s, {100, 463, 284, 34}, "额外伤害  +" + to_string(run.attackBonus(seat)), 21, kMint);
    if (worn && !overflow && !locked)
    {
        if (bag.size() == capacity)
        {
            button(s, {123, 517, 238, 57}, "卸下武器", Action::SelectItem, kBlue, inventory.weapon);
        }
        else
        {
            button(s, {123, 517, 238, 57}, "卸下武器", Action::Equip);
        }
    }
    text(s,
         {421, 202, 330, 39},
         "背包     " + to_string(bag.size()) + " / " + to_string(capacity),
         23,
         overflow ? kRose : kPaper);
    if (bag.empty())
    {
        text(s, {421, 350, 330, 54}, "战斗胜利后获得武器", 21, kLilac);
    }
    for (auto i = page * kPageSize; i < std::min((page + 1) * kPageSize, bag.size()); ++i)
    {
        const auto id = bag[i];
        const auto* item = gear(id);
        if (item)
        {
            const auto y = 250 + static_cast<int>(i % kPageSize) * 66;
            const auto title = std::string(item->name) + "    +" + to_string(item->damage);
            button(s,
                   {429, y, 312, 55},
                   title,
                   Action::SelectItem,
                   id == selected ? kMint : kBlue,
                   id);
        }
    }
    pages(s, page, bag.size(), 320);
    if (locked)
    {
        text(s, {793, 348, 382, 64}, "选路期间不能调整装备", 22, kLilac);
        return;
    }
    if (worn && selected == inventory.weapon && bag.size() == capacity)
    {
        text(s, {791, 287, 386, 48}, "背包已满", 25, kRose);
        text(s, {791, 355, 386, 48}, "卸下后需弃置一件武器。", 22, kPaper);
        button(s, {815, 468, 338, 58}, "确认卸下", Action::Equip, kRose);
        return;
    }
    if (std::ranges::find(bag, selected) == bag.end())
    {
        text(s,
             {791, 315, 386, 49},
             overflow ? "背包已满，请选择弃置物品" : "选择背包中的武器",
             23,
             overflow ? kRose : kGold);
        text(s, {791, 382, 386, 48}, "放在背包内的装备不生效。", 21, kLilac);
        return;
    }
    const auto* next = gear(selected);
    const int diff = next->damage - run.attackBonus(seat);
    text(s, {791, 214, 386, 44}, std::string(next->name), 27, kGold);
    text(s, {791, 277, 386, 41}, "换装后额外伤害  +" + to_string(next->damage), 23);
    text(s,
         {791, 319, 386, 39},
         "变化    " + std::string(diff > 0 ? "+" : "") + to_string(diff),
         22,
         diff < 0 ? kRose : kMint);
    text(s, {791, 380, 386, 34}, "每张牌的首次攻击享受加成。", 20, kLilac);
    text(s, {791, 414, 386, 34}, "多段只加首段，群攻每个目标一次。", 19, kLilac);
    if (overflow)
    {
        text(s, {791, 460, 386, 40}, "超出容量，需弃置 1 件", 21, kRose);
    }
    else
    {
        button(s,
               {815, 453, 338, 54},
               worn ? "确认换装" : "确认穿戴",
               Action::Equip,
               kMint,
               selected);
    }
    button(s, {815, 519, 338, 54}, "弃置所选武器", Action::DiscardGear, kRose, selected);
}

void drawGearShop(Screen& s, const Run& run, std::size_t seat, std::uint32_t selected, bool waiting)
{
    using application::GearOffer;
    const auto& bag = run.state(seat).inventory.bag;
    const auto balance = run.balance(seat);
    panel(s, {115, 190, 480, 402}, kBlue, kBorder);
    panel(s, {619, 190, 546, 402}, kBlue, kBorder);
    text(s, {130, 198, 450, 48}, "每个角色在本店限购一件", 23, kPaper);
    int y = 258;
    for (const auto& item : application::weapons())
    {
        const auto label = std::string(item.name) + "    +" + to_string(item.damage) +
                           " 伤害      " + to_string(item.price) + " 金";
        button(s,
               {142, y, 426, 69},
               label,
               Action::SelectItem,
               selected == item.id ? kMint : kBlue,
               item.id);
        y += 84;
    }
    text(s, {130, 516, 450, 52}, "购买后放入背包，回到地图再穿戴。", 21, kLilac);
    text(s,
         {634, 204, 516, 49},
         character(run, seat) + "    背包 " + to_string(bag.size()) + " / " +
             to_string(run.economy().capacity),
         24,
         kGold);
    text(s,
         {634, 263, 516, 40},
         "玩家 " + to_string(run.playerId(seat) + 1) + "    余额 " + to_string(balance) + " 金",
         23,
         kMint);
    const auto* item = gear(selected);
    const auto status = run.gearOffer(seat, item ? selected : application::weapons().front().id);
    if (item)
    {
        text(s,
             {634, 322, 516, 41},
             "穿戴后额外伤害    +" + to_string(run.attackBonus(seat)) + "   →   +" +
                 to_string(item->damage),
             22,
             kPaper);
    }
    if (waiting || status == GearOffer::Locked || status == GearOffer::Unavailable)
    {
        text(s, {634, 418, 516, 48}, waiting ? "等待队友确认" : "请先撤销所有购物确认", 22, kLilac);
    }
    else if (status == GearOffer::Purchased)
    {
        text(s, {634, 418, 516, 48}, "该角色已在本店购买过武器", 22, kMint);
    }
    else if (status == GearOffer::Full)
    {
        text(s, {634, 418, 516, 48}, "背包已满，请在地图上清理背包", 22, kRose);
    }
    else if (!item)
    {
        text(s, {634, 418, 516, 48}, "选择武器查看报价", 23, kLilac);
    }
    else if (status == GearOffer::InsufficientGold)
    {
        text(s,
             {634, 418, 516, 48},
             "金币不足，还差 " + to_string(item->price - balance) + " 金",
             22,
             kRose);
    }
    else
    {
        text(s,
             {634, 373, 516, 40},
             "立即付款，购买后剩余 " + to_string(balance - item->price) + " 金",
             22,
             kMint);
        const auto pending = application::orderTotals(run)[run.playerId(seat)];
        if (pending > balance - item->price)
        {
            text(s, {634, 417, 516, 40}, "购买后金币不足以支付已选商品", 20, kRose);
        }
        button(s,
               {701, 476, 382, 70},
               "确认购买    -" + to_string(item->price) + " 金",
               Action::BuyGear,
               kGold,
               selected);
    }
}

void drawRemoval(Screen& s,
                 const Run& run,
                 const Names& names,
                 std::size_t seat,
                 std::size_t page,
                 std::uint32_t item,
                 bool locked,
                 int minimum)
{
    const auto& deck = run.state(seat).deck;
    const int price = run.economy().removePrice;
    const auto balance = run.balance(seat);
    panel(s, {115, 190, 480, 402}, kBlue, kBorder);
    panel(s, {619, 190, 546, 402}, kBlue, kBorder);
    const auto count = deck.size();
    text(s, {130, 198, 450, 44}, "本局牌组    " + to_string(count) + " 张", 24, kPaper);
    for (auto i = page * kPageSize; i < std::min((page + 1) * kPageSize, count); ++i)
    {
        const auto id = static_cast<std::uint32_t>(deck[i].id);
        const auto title = to_string(i + 1) + "    " + names.at(deck[i].definition);
        const int y = 247 + static_cast<int>(i % kPageSize) * 66;
        button(s, {142, y, 426, 55}, title, Action::SelectItem, id == item ? kMint : kBlue, id);
    }
    pages(s, page, count, 312);
    const auto card = std::ranges::find(deck, battle::CardId{item}, &battle::BattleCard::id);
    text(s, {635, 208, 514, 42}, character(run, seat), 26, kGold);
    text(s,
         {635, 260, 514, 37},
         "玩家 " + to_string(run.playerId(seat) + 1) + "    余额 " + to_string(balance) + " 金",
         22,
         kMint);
    text(s, {635, 312, 514, 38}, "移除一张卡牌需要 " + to_string(price) + " 金", 22);
    if (card != deck.end())
    {
        text(s,
             {635, 373, 514, 41},
             "移除「" + names.at(card->definition) + "」后剩余 " + to_string(count - 1) + " 张",
             22,
             kPaper);
    }
    if (locked || balance < price || count <= static_cast<std::size_t>(minimum))
    {
        const auto message = locked            ? "选路期间不能移除卡牌"
                             : balance < price ? "金币不足"
                                               : "牌组至少保留 " + to_string(minimum) + " 张牌";
        text(s, {635, 478, 514, 64}, message, 23, kRose);
    }
    else if (card != deck.end())
    {
        button(s,
               {710, 468, 364, 69},
               "确认移除    -" + to_string(price) + " 金",
               Action::ConfirmRemoval,
               kRose,
               item);
    }
    else
    {
        text(s, {635, 475, 514, 54}, "请选择要移除的卡牌", 22, kLilac);
    }
}
} // namespace

void Game::drawEquipment(Screen& s) const
{
    using namespace ui;
    panel(s, {64, 24, 1152, 666}, kInk, kBorder);
    const bool treasures = mOverlay == Action::Treasures;
    const bool removal = mOverlay == Action::RemoveCard;
    const bool shop = mOverlay == Action::GearShop;
    const auto title = treasures ? "本局宝物"
                       : shop    ? "武器商店"
                       : removal ? "移除卡牌"
                                 : "角色装备";
    text(s, {143, 41, 994, 56}, title, 32, kGold);
    button(s, {508, 615, 264, 56}, shop ? "取消" : "返回", Action::Close, kMint);
    if (treasures)
    {
        drawTreasureList(s, mRun, mItem);
        return;
    }
    const auto seat = mInventorySeat;
    drawOwners(s, mRun, seat, mRoom.seat());
    if (seat >= mRun.seats() || mRun.controllers()[seat] != mRoom.seat())
    {
        text(s, {130, 290, 1020, 80}, "请选择自己控制的角色", 24, kLilac);
        return;
    }
    if (shop)
    {
        drawGearShop(s, mRun, seat, mItem, mWaiting);
        return;
    }
    bool locked = mRun.state().phase != application::RunPhase::Map;
    for (std::size_t i = 0; i < mRun.seats(); ++i)
    {
        locked |= mRun.state(i).routeVote.has_value();
    }
    const auto count =
        removal ? mRun.state(seat).deck.size() : mRun.state(seat).inventory.bag.size();
    const auto last = count ? (count - 1) / kPageSize : 0;
    const auto page = std::min(last, mOverlay.top().page);
    if (last)
    {
        text(s,
             {146, 620, 254, 48},
             "第 " + to_string(page + 1) + " / " + to_string(last + 1) + " 页",
             20,
             kLilac);
    }
    if (removal)
    {
        drawRemoval(s, mRun, mNames, seat, page, mItem, locked, mSetup.handSize);
    }
    else
    {
        drawBag(s, mRun, seat, mItem, page, locked);
    }
}
} // namespace milk::viewmodel

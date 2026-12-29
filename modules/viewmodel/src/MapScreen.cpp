#include "milk/viewmodel/Game.hpp"

#include "ScreenParts.hpp"
#include "milk/application/Economy.hpp"
#include "milk/application/Run.hpp"
#include "milk/application/World.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace milk::viewmodel
{
using namespace ui;
using application::NodeKind;

using std::to_string;

namespace
{
using application::Node;
using application::NodeId;
using application::Run;
using application::RunState;
struct MapLayout
{
    std::size_t levels;
    std::map<NodeId, Rect> tiles;
    std::set<NodeId> wet{};
};

MapLayout layout(const Run& run, std::vector<NodeId> level)
{
    std::vector<std::vector<NodeId>> floors;
    while (!level.empty())
    {
        floors.push_back(level);
        level.clear();
        for (auto id : floors.back())
        {
            for (auto next : run.findNode(id)->next)
            {
                if (std::ranges::find(level, next) == level.end())
                {
                    level.push_back(next);
                }
            }
        }
    }
    MapLayout result{floors.size(), {}};
    const bool compact = floors.size() >= 5;
    const int width = compact ? 138 : 172;
    const int spaces = std::max(1, static_cast<int>(floors.size()) - 1);
    for (std::size_t i = 0; i < floors.size(); ++i)
    {
        const int x = 361 + static_cast<int>(i) * (compact ? 806 : 746) / spaces;
        for (std::size_t j = 0; j < floors[i].size(); ++j)
        {
            const int y = 391 - static_cast<int>(i) * (compact ? 22 : 28) +
                          (floors[i].size() == 1 ? 0 : (j == 0 ? -108 : 108));
            result.tiles.emplace(floors[i][j], Rect{x - width / 2, y - 76, width, 152});
            if (rainRemaining(run.world(), run.floor(), i))
            {
                result.wet.insert(floors[i][j]);
            }
        }
    }
    return result;
}

bool contains(const std::vector<NodeId>& nodes, NodeId id)
{
    return std::ranges::find(nodes, id) != nodes.end();
}

void road(Screen& s, Rect from, Rect to, Color tint)
{
    // 连线从相邻牌子的边缘起止，斜线使用单独的端点，避免遮住同层直线。
    const int offset = std::abs(to.y - from.y) > 80 ? (to.y > from.y ? 34 : -34) : 0;
    const int x = from.x + from.w;
    const int y = from.y + from.h / 2 + offset;
    const int dx = to.x - x;
    const int dy = to.y + to.h / 2 - offset - y;
    const int steps = std::max(5, std::max(std::abs(dx), std::abs(dy)) / 13);
    for (int i = 1; i < steps; ++i)
    {
        const int px = x + dx * i / steps;
        const int py = y + dy * i / steps;
        box(s, {px - 5, py - 5, 10, 10}, kInk, 205);
        box(s, {px - 3, py - 3, 6, 6}, tint);
    }
}

void routes(Screen& s, const Run& run, const RunState& state, const MapLayout& map)
{
    for (const auto& node : run.nodes())
    {
        const bool walked = contains(state.path, node.id);
        for (auto next : node.next)
        {
            const bool available = walked && contains(state.choices, next);
            const bool done = walked && contains(state.path, next);
            road(s,
                 map.tiles.at(node.id),
                 map.tiles.at(next),
                 done ? kMint : (available ? kGold : kPaper));
        }
    }
}

struct Landmark
{
    const char* icon;
    std::string label;
};

Landmark describe(const Node& node)
{
    switch (node.kind)
    {
        case NodeKind::Rest:
            return {"fire", "回复 " + to_string(node.heal) + " 生命"};
        case NodeKind::Shop:
            return {"shield", "商店"};
        case NodeKind::Story:
            return {"star", "剧情"};
        case NodeKind::Boss:
            return {"needles", "首领"};
        case NodeKind::Treasure:
            return {"star", "获得宝物"};
        case NodeKind::Battle:
            return {"sword",
                    node.enemies.empty() ? "战斗" : "战斗 × " + to_string(node.enemies.size())};
    }
    return {"sword", "战斗"};
}

void location(Screen& s,
              const RunState& state,
              const Node& node,
              Rect tile,
              bool canVote,
              bool wet = false)
{
    const int x = tile.x + tile.w / 2;
    const int y = tile.y + tile.h / 2;
    const bool open = contains(state.choices, node.id);
    const bool done = contains(state.path, node.id);
    const bool current = done && state.path.back() == node.id;
    const bool boss = node.kind == NodeKind::Boss;
    const auto color = open ? kGold : (done ? kMint : (boss ? kRose : kLilac));
    auto info = describe(node);
    if (!done && wet)
    {
        if (node.kind == NodeKind::Rest)
        {
            info.label = "雨中回复 " + to_string(node.heal);
        }
        else if (node.kind == NodeKind::Battle || boss)
        {
            info.label = "阵雨 · " + std::string(boss ? "首领" : "战斗");
        }
    }
    panel(s, tile, open ? 0x534068 : kBlue, open || done || boss ? color : kBorder);
    sprite(s, {x - 33, y - 68, 66, 66}, done ? "leaf" : info.icon);
    text(s, {tile.x + 6, y, tile.w - 12, 34}, node.name, tile.w < 160 ? 21 : 24, color);
    text(s,
         {tile.x + 6, y + 34, tile.w - 12, 30},
         current ? "当前地点" : (done ? "已通过" : info.label),
         tile.w < 160 ? 17 : 19,
         current ? kMint : (open ? kWhite : kLilac));
    if (state.routeVote == node.id)
    {
        box(s, {tile.x + 12, y - 77, tile.w - 24, 7}, kMint);
    }
    if (open && canVote)
    {
        s.buttons.push_back({tile, Action::Route, node.id.value});
        box(s, {x - 57, y + 73, 114, 5}, kGold);
    }
}

void drawVotes(Screen& s, const Run& run, std::size_t focus, const std::string& notice)
{
    box(s, {0, 595, 1280, 125}, kInk, 230);
    box(s, {0, 595, 1280, 3}, kBorder);
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        const auto& member = run.state(seat);
        const int x = 16 + static_cast<int>(seat) * 161;
        panel(s,
              {x, 608, 151, 96},
              seat == focus ? 0x214559 : kBlue,
              seat == focus ? kMint : kBorder);
        text(s,
             {x + 4, 612, 144, 28},
             to_string(run.controllers()[seat] + 1) + "P " + kHeroes[run.avatars()[seat]].name,
             19,
             kPaper);
        text(s, {x + 4, 639, 144, 28}, hp(member.health, member.maxHealth), 18, kMint);
        const auto ballot = member.routeVote ? run.findNode(*member.routeVote) : nullptr;
        text(s, {x + 4, 668, 144, 28}, ballot ? ballot->name : "等待选择", 18, kGold);
    }
    const auto hint = run.conflict()               ? "意见不一，请重新选择"
                      : !run.canVote(focus)        ? "等待队友选路"
                      : run.state(focus).routeVote ? "已投票，等待队友"
                                                   : "点击金色地点投票";
    text(s, {828, 609, 432, 89}, notice.empty() ? hint : notice, 23, kGold);
}

void chooseAvatar(Screen& s, std::size_t focus, const application::RunSetup& setup)
{
    box(s, {0, 595, 1280, 125}, kInk, 222);
    box(s, {0, 595, 1280, 3}, kBorder);
    const auto& sets = setup.loadouts;
    const auto title = sets.empty() ? "选择角色" : sets[focus].name;
    text(s, {14, 615, 216, 42}, title, 27, kDeckTints[focus]);
    text(s, {14, 658, 216, 32}, "点击金色地点出发", 20, kGold);
    for (std::size_t i = 0; i < std::min(setup.mode.avatarCount, kHeroes.size()); ++i)
    {
        const int x = 245 + static_cast<int>(i) * 203;
        const Rect tile{x, 611, 189, 92};
        const bool selected = focus == i;
        const auto accent = kDeckTints[i];
        panel(s, tile, selected ? 0x283751 : kBlue, selected ? accent : kBorder);
        sprite(s, {x + 10, 617, 80, 80}, kHeroes[i].sprite);
        text(s, {x + 84, 616, 99, sets.empty() ? 82 : 44}, kHeroes[i].name, 24, kWhite);
        if (!sets.empty())
        {
            text(s, {x + 83, 660, 100, 31}, sets[i].style, 18, accent);
        }
        if (selected)
        {
            box(s, {x + 12, tile.y, tile.w - 24, 5}, accent);
        }
        s.buttons.push_back({tile, Action::ChooseHero, static_cast<std::uint32_t>(i)});
    }
}
// 新版地图只显示路线标志与文字。队员的牌组和生命由顶部栏随焦点切换。
void drawCampaignStatus(Screen& s, const Run& run, const RunState& state, std::size_t levels)
{
    constexpr Color kRain = 0x8edcff;
    const auto& world = run.world();
    const auto floor = run.floor();
    const auto remaining = rainRemaining(world, floor, state.path.size());
    const bool wetland = std::ranges::binary_search(world.wetlands, floor);
    panel(s, {20, 100, 244, 442}, kInk, kBorder);
    text(s, {26, 113, 232, 44}, "星露之塔", 32, kPaper);
    text(s,
         {26, 158, 232, 36},
         "第 " + to_string(floor) + " / " + to_string(world.floors) + " 层",
         24,
         kMint);
    const auto width = 196 / std::max(1, static_cast<int>(levels));
    for (std::size_t step = 0; step < levels; ++step)
    {
        const auto color = step < state.path.size()    ? kMint
                           : step == state.path.size() ? kGold
                                                       : kBorder;
        box(s, {44 + static_cast<int>(step) * width, 207, width - 5, 7}, color);
    }
    const auto current = state.path.empty() ? "本层入口" : run.findNode(state.path.back())->name;
    text(s, {25, 225, 234, 35}, "当前位置 · " + current, 20);
    box(s, {38, 274, 208, 2}, kBorder);
    sprite(s, {115, 290, 54, 54}, remaining ? "wave" : "leaf");
    const auto weather = remaining ? "湿地 · 阵雨" : (wetland ? "湿地 · 放晴" : "山道 · 晴");
    text(s, {26, 347, 232, 37}, weather, 24, remaining ? kRain : kMint);
    if (remaining)
    {
        text(s, {25, 388, 234, 34}, "剩余 " + to_string(remaining) + " 个地点", 19, kLilac);
        text(s, {25, 437, 234, 33}, "营地额外恢复 " + to_string(world.rainHeal) + " 生命", 19);
        text(s, {25, 475, 234, 33}, "地面怪开场加 1 层盾", 19);
    }
    else
    {
        text(s, {25, 403, 234, 34}, "当前无天气加成", 19, kLilac);
        text(s, {25, 463, 234, 34}, "沿金色路线前进", 19, kGold);
    }
    const auto exit = std::ranges::find_if(run.nodes(),
                                           [](const Node& node)
                                           {
                                               return node.next.empty();
                                           });
    if (exit != run.nodes().end())
    {
        panel(s, {919, 82, 332, 42}, kInk, kBorder);
        text(s, {924, 83, 321, 40}, "本层目标 · " + exit->name, 21, kPaper);
    }
}

std::string ballots(const Run& run)
{
    std::set<std::size_t> players;
    std::string line;
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        const auto id = run.playerId(seat);
        if (!players.insert(id).second)
        {
            continue;
        }
        const auto vote = run.state(seat).routeVote;
        line += "  P" + to_string(id + 1) + "  " + (vote ? run.findNode(*vote)->name : "等待选路") +
                "  ";
    }
    return line;
}

std::string overflowNotice(const Run& run)
{
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        if (run.state(seat).inventory.bag.size() > run.economy().capacity)
        {
            return "P" + to_string(run.playerId(seat) + 1) + " 的 " + to_string(seat + 1) +
                   " 号位背包已满，请先到装备页弃置一件";
        }
    }
    return {};
}

void drawCampaignFooter(Screen& s,
                        const Run& run,
                        std::size_t seat,
                        bool online,
                        const std::string& notice)
{
    const auto& state = run.state(seat);
    const auto overflow = overflowNotice(run);
    const auto& inventory = state.inventory;
    std::size_t treasures = 0;
    for (std::size_t i = 0; i < run.seats(); ++i)
    {
        treasures += run.state(i).inventory.treasures.size();
    }
    box(s, {0, 595, 1280, 125}, kInk, 237);
    box(s, {0, 595, 1280, 3}, kBorder);
    button(s,
           {20, 621, 164, 68},
           "装备  " + to_string(inventory.bag.size()) + "/" + to_string(run.economy().capacity),
           Action::Inventory,
           overflow.empty() ? kBlue : kRose);
    button(s, {197, 621, 140, 68}, "宝物  " + to_string(treasures), Action::Treasures);
    button(s,
           {350, 621, 155, 68},
           "删牌  " + to_string(run.economy().removePrice) + " 金",
           Action::RemoveCard);
    const auto hint = run.conflict()       ? "意见不一，请重新选择"
                      : !run.canVote(seat) ? "等待队友选路"
                      : state.routeVote    ? "已投票，等待队友"
                      : online             ? "点击金色地点投票"
                                           : "点击金色地点继续";
    const auto& title = overflow.empty() ? notice : overflow;
    text(s,
         {521, 611, 739, 45},
         title.empty() ? hint : title,
         23,
         overflow.empty() ? kGold : kRose);
    const auto detail =
        online ? ballots(run) : "金色 · 可前往      绿色 · 已通过      紫色 · 未到达";
    text(s, {521, 660, 739, 38}, detail, 20, kLilac);
}

// 按实际付款规则展示预选的赞助人。票数改变后跟随草稿刷新，账本仍在统一结算时写入。
std::string
payment(const Run& run, std::size_t seat, const Node& node, const application::NodeOption& opt)
{
    if (!opt.price)
    {
        return "免费";
    }
    const auto amount = "支付 " + to_string(opt.price) + " 金";
    if (!node.decision)
    {
        return "P" + to_string(run.playerId(seat) + 1) + " " + amount;
    }
    std::optional<std::size_t> sponsor;
    for (std::size_t i = 0; i < run.seats(); ++i)
    {
        if (run.canVote(i) && run.state(i).option == opt.id &&
            (!sponsor || run.playerId(i) < *sponsor))
        {
            sponsor = run.playerId(i);
        }
    }
    return sponsor ? "暂由 P" + to_string(*sponsor + 1) + " " + amount : "赞成者" + amount;
}

// 同一位玩家的多个战位共用钱包。显示与结算相同的合计，改选时即时更新。
std::string orderHint(const Run& run, const Node& node, std::size_t seat)
{
    if (!run.economy().enabled || node.decision)
    {
        return {};
    }
    const auto totals = application::orderTotals(run);
    for (std::size_t player = 0; player < totals.size(); ++player)
    {
        const auto deficit = totals[player] - run.wallets()[player];
        if (deficit > 0)
        {
            return "P" + to_string(player + 1) + " 合计 " + to_string(totals[player]) +
                   " 金，余额 " + to_string(run.wallets()[player]) + " 金，还差 " +
                   to_string(deficit) + " 金，请改选或跳过";
        }
    }
    for (const auto& item : node.options)
    {
        if (!item.stock)
        {
            continue;
        }
        std::size_t count = 0;
        for (std::size_t i = 0; i < run.seats(); ++i)
        {
            count += run.state(i).option == item.id;
        }
        if (count > item.stock)
        {
            return "「" + item.name + "」已选 " + to_string(count) + " 件，库存仅 " +
                   to_string(item.stock) + " 件，请改选或跳过";
        }
    }
    const auto player = run.playerId(seat);
    if (run.conflict() || !totals[player])
    {
        return {};
    }
    return "P" + to_string(player + 1) + " 合计 " + to_string(totals[player]) + " 金，支付后剩余 " +
           to_string(run.balance(seat) - totals[player]) + " 金    ·    " +
           (run.state(seat).confirmed ? "等待队友确认" : "全部确认后结算");
}

void drawPrice(Screen& s,
               const application::NodeOption& opt,
               const Names& names,
               int x,
               int width,
               const std::string& payer)
{
    std::string details;
    if (opt.heal)
    {
        details += "回复 " + to_string(opt.heal) + " 生命  ";
    }
    if (opt.gold)
    {
        details += "获得 " + to_string(opt.gold) + " 金  ";
    }
    if (opt.card)
    {
        details += names.at(*opt.card);
    }
    text(s, {x + 11, 308, width - 22, 40}, details, 19, kMint);
    auto cost = std::string(opt.owner == application::ResourceOwner::Team ? "队伍  " : "个人  ") +
                to_string(opt.price) + " 金";
    if (!payer.empty())
    {
        cost = payer;
    }
    if (opt.stock)
    {
        cost += "   限 " + to_string(opt.stock);
    }
    text(s, {x + 11, 350, width - 22, 40}, cost, 21, kGold);
}

} // namespace

void Game::drawMap(Screen& s) const
{
    const auto& run = localState();
    const auto& mode = mSetup.mode;
    const auto map = layout(mRun, mSetup.entries);
    if (mRun.economy().enabled)
    {
        button(s,
               {550, 10, 145, 50},
               "钱包 " + to_string(mRun.balance(mSeat)) + " 金",
               Action::Wallet,
               kGold);
        drawCampaignStatus(s, mRun, run, map.levels);
        if (canRehost())
        {
            button(s, {706, 10, 181, 50}, "用此进度开房", Action::Rehost, kMint);
        }
        routes(s, mRun, run, map);
        const bool canVote = mRun.canVote(mSeat) && !mWaiting && !mRun.hasOverflow();
        for (const auto& node : mRun.nodes())
        {
            location(s, run, node, map.tiles.at(node.id), canVote, map.wet.contains(node.id));
        }
        drawCampaignFooter(s, mRun, mSeat, online(), online() ? mNotice : mMessage);
        return;
    }
    // 旧规则包保留原有入口和金币操作。
    if (mode.startingGold > 0)
    {
        button(s, {550, 10, 145, 50}, to_string(run.gold) + " 金", Action::Wallet);
    }
    box(s, {41, 85, 320, 114}, kInk, 183);
    text(s, {38, 90, 330, 62}, "星露之塔", 47, kPaper);
    text(s,
         {44, 152, 318, 36},
         "第 " + to_string(run.path.size() + 1) + " 层   /   共 " + to_string(map.levels) + " 层",
         23,
         kLilac);
    sprite(s, {48, 199, 188, 188}, kHeroes[mHeroIndex].sprite);
    if (!online() && run.path.empty())
    {
        if ((mode.maxParticipants >= 2 && mode.maxCharacters >= 2) || mode.minParticipants > 1)
        {
            button(s, {42, 409, 200, 66}, "局域网联机", Action::Lan, kMint);
        }
        if (mode.maxCharacters > mode.minCharacters)
        {
            button(s,
                   {42, 491, 200, 56},
                   "队伍  " + to_string(mPartySize) + "  人  +",
                   Action::TeamSize);
        }
        if (mProgress.latest())
        {
            button(s, {706, 10, 181, 50}, "继续上次远征", Action::Resume, kGold);
        }
    }
    else if (canRehost())
    {
        button(s, {42, 409, 200, 66}, "用此进度开房", Action::Rehost, kMint);
    }
    routes(s, mRun, run, map);
    const bool canVote = mRun.canVote(mSeat) && !mWaiting;
    for (const auto& node : mRun.nodes())
    {
        location(s, run, node, map.tiles.at(node.id), canVote);
    }
    if (online())
    {
        drawVotes(s, mRun, mSeat, mNotice);
    }
    else if (run.path.empty())
    {
        chooseAvatar(s, mHeroIndex, mSetup);
    }
    else
    {
        panel(s, {298, 617, 684, 65}, kInk, kBorder);
        text(s,
             {314, 618, 652, 62},
             mMessage.empty() ? "点击金色地点，选择下一步路线"
                              : mMessage + "    ·    选择金色地点继续",
             23,
             kGold);
    }
}

void Game::drawOptions(Screen& s) const
{
    const auto& state = localState();
    const auto& node = *mRun.findNode(state.path.back());
    text(s, {124, 137, 1032, 56}, node.name, 39, kGold);
    const auto modern = mRun.economy().enabled;
    const auto wallet =
        modern ? "P" + to_string(mRun.playerId(mSeat) + 1) + " 钱包 " +
                     to_string(mRun.balance(mSeat)) + " 金   ·   " +
                     (node.decision ? "卡牌与治疗惠及全队，金币按玩家发放"
                                    : "卡牌与治疗仅给当前 " + to_string(mSeat + 1) + " 号位")
               : "个人 " + to_string(state.gold) + " 金    ·    队伍 " +
                     to_string(mRun.teamGold()) + " 金";
    text(s, {100, 196, 1080, 41}, wallet, 22, kMint);
    const bool choosing = !mWaiting && mRun.canVote(mSeat) && !state.confirmed;
    const int width =
        std::min(292, 1152 / static_cast<int>(std::max<std::size_t>(1, node.options.size())));
    int x = 640 - width * static_cast<int>(node.options.size()) / 2;
    for (const auto& opt : node.options)
    {
        const bool chosen = state.option == opt.id;
        Rect r{x + 6, 260, width - 12, 201};
        panel(s, r, chosen ? 0x214559 : kBlue, chosen ? kMint : kBorder);
        text(s, {x + 11, 266, width - 22, 40}, opt.name, 24, kPaper);
        drawPrice(s, opt, mNames, x, width, modern ? payment(mRun, mSeat, node, opt) : "");
        // 详情与选择使用独立热区，查看卡牌不应该改变待确认选项。
        if (opt.card)
        {
            button(s,
                   {x + 25, 396, width - 50, 50},
                   "卡牌详情",
                   Action::InspectPile,
                   kBlue,
                   static_cast<std::uint32_t>(*opt.card));
            r.h = 132;
        }
        if (choosing)
        {
            s.buttons.push_back({r, Action::Choose, opt.id});
        }
        x += width;
    }
    const bool paidBallot = modern && node.decision &&
                            std::ranges::any_of(node.options,
                                                [](const auto& opt)
                                                {
                                                    return opt.price > 0;
                                                });
    const auto hint = mRun.conflict()   ? "余额不足、库存冲突或投票未通过，请重选"
                      : state.confirmed ? "等待队伍确认"
                      : paidBallot      ? "付费选项通过时，赞成者中玩家编号最小者支付一次"
                      : node.decision   ? "按声明投票，一起决定剧情"
                                        : "每个角色选择一项，全部确认后结算";
    const auto order = orderHint(mRun, node, mSeat);
    text(s,
         {77, 482, 1126, 62},
         order.empty() ? hint : order,
         23,
         mRun.conflict() ? kRose : kPaper);
    if (modern && !mWaiting && node.kind == NodeKind::Shop)
    {
        button(s, {69, 573, 239, 63}, "购买武器", Action::GearShop, kMint);
    }
    if (!mWaiting && mRun.canRefresh(mSeat))
    {
        const auto owner =
            modern ? "P" + to_string(mRun.playerId(mSeat) + 1)
                   : (node.refresh.owner == application::ResourceOwner::Team ? "队伍" : "个人");
        button(s,
               {957, 573, 254, 63},
               std::string("刷新  ") + owner + " " + to_string(node.refresh.price) + " 金",
               Action::Refresh);
    }
    if (choosing)
    {
        button(s, {341, 573, 255, 63}, "跳过", Action::Choose, state.option == 0 ? kMint : kBlue);
    }
    if (!mWaiting && state.option && mRun.canVote(mSeat))
    {
        button(s,
               {645, 573, 276, 63},
               state.confirmed ? "撤销确认" : "确认选择",
               state.confirmed ? Action::UndoOption : Action::ConfirmOption,
               kGold);
    }
}

} // namespace milk::viewmodel

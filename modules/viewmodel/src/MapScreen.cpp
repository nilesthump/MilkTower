#include "milk/viewmodel/Game.hpp"

#include "ScreenParts.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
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
            return {"king", "首领"};
        case NodeKind::Battle:
            return {"sword",
                    node.enemies.empty() ? "战斗" : "战斗 × " + to_string(node.enemies.size())};
    }
    return {"sword", "战斗"};
}

void location(Screen& s, const RunState& state, const Node& node, Rect tile, bool canVote)
{
    const int x = tile.x + tile.w / 2;
    const int y = tile.y + tile.h / 2;
    const bool open = contains(state.choices, node.id);
    const bool done = contains(state.path, node.id);
    const bool boss = node.kind == NodeKind::Boss;
    const auto color = open ? kGold : (done ? kMint : (boss ? kRose : kLilac));
    const auto info = describe(node);
    panel(s, tile, open ? 0x534068 : kBlue, open || done || boss ? color : kBorder);
    sprite(s, {x - 33, y - 68, 66, 66}, done ? "leaf" : info.icon);
    text(s, {tile.x + 6, y, tile.w - 12, 34}, node.name, tile.w < 160 ? 21 : 24, color);
    text(s,
         {tile.x + 6, y + 34, tile.w - 12, 30},
         done ? "已通过" : info.label,
         tile.w < 160 ? 17 : 19,
         open ? kWhite : kLilac);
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
void drawPrice(Screen& s, const application::NodeOption& opt, const Names& names, int x, int width)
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
    text(s, {x + 11, 327, width - 22, 43}, details, 19, kMint);
    auto cost = std::string(opt.owner == application::ResourceOwner::Team ? "队伍  " : "个人  ") +
                to_string(opt.price) + " 金";
    if (opt.stock)
    {
        cost += "   限 " + to_string(opt.stock);
    }
    text(s, {x + 11, 386, width - 22, 42}, cost, 22, kGold);
}

} // namespace

void Game::drawMap(Screen& s) const
{
    const auto& run = localState();
    const auto& mode = mSetup.mode;
    const auto map = layout(mRun, mSetup.entries);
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
        s.startMap = true;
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
    text(s,
         {100, 196, 1080, 41},
         "个人 " + to_string(state.gold) + " 金    ·    队伍 " + to_string(mRun.teamGold()) + " 金",
         22,
         kMint);
    const bool choosing = !mWaiting && mRun.canVote(mSeat) && !state.confirmed;
    const int width =
        std::min(292, 1152 / static_cast<int>(std::max<std::size_t>(1, node.options.size())));
    int x = 640 - width * static_cast<int>(node.options.size()) / 2;
    for (const auto& opt : node.options)
    {
        const bool chosen = state.option == opt.id;
        Rect r{x + 6, 260, width - 12, 201};
        panel(s, r, chosen ? 0x214559 : kBlue, chosen ? kMint : kBorder);
        text(s, {x + 11, 277, width - 22, 46}, opt.name, 25, kPaper);
        drawPrice(s, opt, mNames, x, width);
        if (choosing)
        {
            s.buttons.push_back({r, Action::Choose, opt.id});
        }
        x += width;
    }
    const auto hint = mRun.conflict()   ? "余额不足、库存冲突或投票未通过，请重选"
                      : state.confirmed ? "等待队伍确认"
                      : node.decision   ? "按声明投票，一起决定剧情"
                                        : "每个角色选择一项，全部确认后结算";
    text(s, {77, 482, 1126, 62}, hint, 23, kPaper);
    if (!mWaiting && mRun.canRefresh(mSeat))
    {
        const auto owner = node.refresh.owner == application::ResourceOwner::Team ? "队伍" : "个人";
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

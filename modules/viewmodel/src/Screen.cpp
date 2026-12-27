#include "milk/viewmodel/Game.hpp"

#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::viewmodel
{
namespace
{
using namespace battle;
using application::NodeKind;
using application::RunPhase;
using Color = std::uint32_t;
using std::to_string;

constexpr Color kInk = 0x16152e;
constexpr Color kBlue = 0x292747;
constexpr Color kBorder = 0x595781;
constexpr Color kMint = 0x82efc1;
constexpr Color kGold = 0xffd079;
constexpr Color kRose = 0xff8694;
constexpr Color kPaper = 0xfff2d0;
constexpr Color kWhite = 0xfff9ed;
constexpr Color kLilac = 0xccc3ee;
constexpr std::size_t kPageSize = 5;

void box(Screen& screen, Rect rect, Color tint, int opacity = 255)
{
    screen.items.push_back({Kind::Box, rect, tint, 0, {}, opacity});
}

void text(Screen& screen, Rect rect, std::string value, int size, Color tint = kWhite)
{
    screen.items.push_back({Kind::Text, rect, tint, size, std::move(value)});
}

void sprite(Screen& screen, Rect rect, std::string name, int opacity = 255)
{
    screen.items.push_back({Kind::Sprite, rect, kWhite, 0, std::move(name), opacity});
}

void panel(Screen& screen, Rect r, Color fill, Color rim)
{
    box(screen, {r.x + 4, r.y + 6, r.w, r.h}, kInk, 175);
    box(screen, {r.x + 5, r.y, r.w - 10, r.h}, rim);
    box(screen, {r.x, r.y + 5, r.w, r.h - 10}, rim);
    box(screen, {r.x + 3, r.y + 5, r.w - 6, r.h - 10}, fill);
    box(screen, {r.x + 5, r.y + 3, r.w - 10, r.h - 6}, fill);
}

void button(Screen& screen,
            Rect r,
            std::string title,
            Action action,
            Color tint = kBlue,
            std::uint32_t id = 0)
{
    panel(screen, r, tint, tint == kBlue ? kBorder : kPaper);
    text(screen, r, std::move(title), 22, tint == kBlue ? kWhite : kInk);
    screen.buttons.push_back({r, action, id});
}

void pages(Screen& screen, std::size_t page, std::size_t count, int y)
{
    if (page > 0)
    {
        button(screen, {12, y, 62, 78}, "<", Action::Previous);
    }
    if ((page + 1) * kPageSize < count)
    {
        button(screen, {1206, y, 62, 78}, ">", Action::Next);
    }
}

std::string hp(int value, int max)
{
    return to_string(value) + " / " + to_string(max);
}

struct Describe
{
    std::string operator()(Attack v) const
    {
        return std::string{v.target == Target::Selected ? "单体伤害 " : "全体伤害 "} +
               to_string(v.amount) + (v.hits > 1 ? " × " + to_string(v.hits) : "");
    }
    std::string operator()(Draw v) const
    {
        return "抽 " + to_string(v.count) + " 张牌";
    }
    std::string operator()(Heal v) const
    {
        return "回复 " + to_string(v.amount) + " 生命";
    }
    std::string operator()(Shield v) const
    {
        return "抵挡 " + to_string(v.count) + " 次伤害";
    }
    std::string operator()(GainEnergy v) const
    {
        return std::string{v.isTeam ? "全队" : "自身"} + "能量 +" + to_string(v.amount);
    }
    std::string operator()(Drain v) const
    {
        return "第 " + to_string(v.attackIndex + 1) + " 步吸血";
    }
    std::string operator()(KillReward v) const
    {
        return "第 " + to_string(v.attackIndex + 1) + " 步击杀回 " + to_string(v.amount) + " 费";
    }
};

bool targeted(const CardDefinition& definition)
{
    return std::ranges::any_of(definition.steps,
                               [](const Step& step)
                               {
                                   const auto* hit = std::get_if<Attack>(&step);
                                   return hit && hit->target == Target::Selected;
                               });
}

std::string detail(const CardDefinition& card, std::size_t start, std::size_t count)
{
    std::string description;
    for (auto i = start; i < std::min(start + count, card.steps.size()); ++i)
    {
        if (!description.empty())
        {
            description += "\n";
        }
        description += std::visit(Describe{}, card.steps[i]);
    }
    if (start + count < card.steps.size() && start == 0 && count == 5)
    {
        description += "\n…";
    }
    else if (card.exhaust && start + count >= card.steps.size())
    {
        description += "\n消耗";
    }
    return description;
}

std::string icon(const CardDefinition& card)
{
    for (const auto& step : card.steps)
    {
        if (const auto* attack = std::get_if<Attack>(&step))
        {
            if (attack->target == Target::AllEnemies)
            {
                return card.exhaust ? "star" : "wave";
            }
            return attack->hits > 1 ? "needles" : "sword";
        }
    }
    return std::holds_alternative<Shield>(card.steps.front()) ? "shield" : "leaf";
}
} // namespace

void Game::drawCard(Screen& s, DefinitionId id, int x, int y, bool active) const
{
    const auto& def = card(id);
    const Color tint = active ? kMint : (def.exhaust ? kRose : (targeted(def) ? kGold : 0xa6d9ff));
    if (active)
    {
        panel(s, {x - 6, y - 6, 216, 259}, kWhite, kMint);
    }
    panel(s, {x, y, 204, 247}, kPaper, tint);
    box(s, {x + 6, y + 6, 192, 76}, active ? 0x225665 : kBlue);
    sprite(s, {x + 67, y + 9, 70, 70}, icon(def));
    panel(s, {x + 10, y + 11, 42, 42}, tint, kInk);
    text(s, {x + 10, y + 10, 42, 42}, to_string(def.cost), 25, kInk);
    text(s, {x + 12, y + 83, 180, 39}, mNames.at(id), 25, kInk);
    box(s, {x + 22, y + 121, 160, 2}, 0xcbab82);
    text(s, {x + 8, y + 124, 188, 115}, detail(def, 0, 5), 19, kInk);
}

void Game::drawMap(Screen& s) const
{
    const auto& run = mRun.state();
    struct Point
    {
        int x, y;
    };
    std::map<application::NodeId, Point> positions;
    auto level = mSetup.entries;
    std::vector<std::vector<application::NodeId>> floors;
    while (!level.empty())
    {
        floors.push_back(level);
        level.clear();
        for (auto id : floors.back())
        {
            for (auto next : mRun.findNode(id)->next)
            {
                if (std::ranges::find(level, next) == level.end())
                {
                    level.push_back(next);
                }
            }
        }
    }
    box(s, {41, 85, 320, 114}, kInk, 183);
    text(s, {38, 90, 330, 62}, "星露之塔", 47, kPaper);
    text(s,
         {44, 152, 318, 36},
         "第 " + to_string(run.path.size() + 1) + " 层   /   共 " + to_string(floors.size()) +
             " 层",
         23,
         kLilac);
    sprite(s, {48, 199, 188, 188}, kHeroes[mHeroIndex].sprite);
    for (std::size_t i = 0; i < floors.size(); ++i)
    {
        const int x = 361 + static_cast<int>(i) * 746 /
                                static_cast<int>(std::max<std::size_t>(1, floors.size() - 1));
        for (std::size_t j = 0; j < floors[i].size(); ++j)
        {
            const int y = 391 - static_cast<int>(i) * 28 +
                          (floors[i].size() == 1 ? 0 : (j == 0 ? -108 : 108));
            positions[floors[i][j]] = {x, y};
        }
    }
    for (const auto& node : mRun.nodes())
    {
        const auto a = positions.at(node.id);
        for (auto next : node.next)
        {
            const auto b = positions.at(next);
            const bool walked = std::ranges::find(run.path, node.id) != run.path.end() &&
                                std::ranges::find(run.path, next) != run.path.end();
            for (int t = 1; t < 18; ++t)
            {
                box(s,
                    {a.x + (b.x - a.x) * t / 18 - 3, a.y + (b.y - a.y) * t / 18 - 3, 7, 7},
                    walked ? kMint : kPaper,
                    walked ? 255 : 155);
            }
        }
    }
    for (const auto& node : mRun.nodes())
    {
        const auto [x, y] = positions.at(node.id);
        const bool open = std::ranges::find(run.choices, node.id) != run.choices.end();
        const bool done = std::ranges::find(run.path, node.id) != run.path.end();
        const bool boss = node.kind == NodeKind::Boss;
        const bool rest = node.kind == NodeKind::Rest;
        const auto color = open ? kGold : (done ? kMint : (boss ? kRose : kLilac));
        const Rect tile{x - 86, y - 76, 172, 152};
        panel(s, tile, open ? 0x534068 : kBlue, open || done || boss ? color : kBorder);
        sprite(s,
               {x - 33, y - 68, 66, 66},
               done ? "leaf" : (rest ? "fire" : (boss ? "king" : "sword")));
        text(s, {x - 80, y, 160, 34}, node.name, 24, color);
        std::string label = rest ? "回复 " + to_string(node.heal) + " 生命"
                                 : (boss ? "首领" : "战斗 × " + to_string(node.enemies.size()));
        text(s, {x - 80, y + 34, 160, 30}, done ? "已通过" : label, 19, open ? kWhite : kLilac);
        if (open)
        {
            s.buttons.push_back({tile, Action::Route, node.id});
            box(s, {x - 57, y + 73, 114, 5}, kGold);
        }
    }
    if (run.path.empty())
    {
        box(s, {0, 595, 1280, 125}, kInk, 222);
        box(s, {0, 595, 1280, 3}, kBorder);
        text(s, {14, 615, 226, 42}, "选择角色", 27, kMint);
        text(s, {14, 658, 226, 32}, "再点击金色地点", 20, kGold);
        for (std::size_t i = 0; i < kHeroes.size(); ++i)
        {
            const int x = 245 + static_cast<int>(i) * 203;
            const Rect tile{x, 611, 189, 92};
            const bool selected = mHeroIndex == i;
            panel(s, tile, selected ? 0x214559 : kBlue, selected ? kMint : kBorder);
            sprite(s, {x + 10, 617, 80, 80}, kHeroes[i].sprite);
            text(s, {x + 88, 613, 91, 88}, kHeroes[i].name, 25, selected ? kMint : kWhite);
            s.buttons.push_back({tile, Action::ChooseHero, static_cast<std::uint32_t>(i)});
        }
        return;
    }
    panel(s, {298, 617, 684, 65}, kInk, kBorder);
    text(s,
         {314, 618, 652, 62},
         mMessage.empty() ? "点击金色地点，选择下一步路线" : mMessage + "    ·    选择金色地点继续",
         23,
         kGold);
}

void Game::drawBattle(Screen& s) const
{
    const auto& state = *mRun.battleState();
    const auto& hero = state.characters.front();
    const auto* chosen = selected();
    const auto* def = chosen ? &card(chosen->definition) : nullptr;
    const bool canUse = def && def->cost <= hero.energy;
    const auto& node = *mRun.findNode(mRun.state().path.back());
    const bool boss = node.kind == NodeKind::Boss;
    panel(s, {38, 86, 286, 51}, kInk, kBorder);
    text(s, {42, 87, 278, 49}, node.name + "   ·   回合 " + to_string(state.turn), 21);
    const auto& avatar = kHeroes[mHeroIndex];
    sprite(s, {138, 142, 196, 196}, avatar.sprite);
    panel(s, {71, 340, 330, 48}, kInk, kBorder);
    text(s, {74, 340, 88, 48}, avatar.name, 23, kGold);
    box(s, {161, 351, 2, 26}, kBorder);
    text(s,
         {165, 340, 232, 48},
         "能量 " + to_string(hero.energy) + "    护盾 " + to_string(hero.body.shields),
         23,
         kMint);
    for (std::size_t i = 0; i < state.enemies.size(); ++i)
    {
        const auto& enemy = state.enemies[i];
        if (enemy.body.health == 0)
        {
            continue;
        }
        const int x = state.enemies.size() == 1 ? 943 : 783 + static_cast<int>(i) * 298;
        const bool aim = canUse && targeted(*def);
        const Rect bounds{x - 128, 88, 256, 302};
        if (aim)
        {
            box(s, bounds, kGold, 44);
            box(s, {bounds.x, bounds.y, bounds.w, 4}, kGold);
            box(s, {bounds.x, bounds.y + bounds.h - 4, bounds.w, 4}, kGold);
            box(s, {bounds.x, bounds.y, 4, bounds.h}, kGold);
            box(s, {bounds.x + bounds.w - 4, bounds.y, 4, bounds.h}, kGold);
            s.buttons.push_back({bounds, Action::Target, static_cast<std::uint32_t>(enemy.id)});
        }
        const int size = boss ? 200 : 174;
        sprite(s, {x - size / 2, 338 - size, size, size}, boss ? "king" : (i == 0 ? "cap" : "bat"));
        panel(s, {x - 110, 96, 220, 42}, kInk, aim ? kGold : kBorder);
        text(s,
             {x - 109, 96, 218, 42},
             "攻击 " + to_string(enemy.attack) + "    防御 " + to_string(enemy.body.defense),
             20,
             kRose);
        panel(s, {x - 111, 336, 222, 48}, kInk, kBorder);
        box(s, {x - 104, 373, 208 * enemy.body.health / enemy.body.maxHealth, 6}, kRose);
        text(s, {x - 108, 336, 216, 37}, hp(enemy.body.health, enemy.body.maxHealth), 21);
    }
    box(s, {0, 389, 1280, 46}, kInk, 193);
    box(s, {0, 435, 1280, 285}, kInk, 230);
    box(s, {0, 435, 1280, 3}, kBorder);
    if (state.phase == Phase::Grace)
    {
        text(s, {224, 462, 832, 60}, hero.hasEnded ? "结束本回合？" : "没有可用的手牌", 31, kGold);
        text(s, {224, 521, 832, 42}, "剩余手牌将被弃置，随后敌方行动", 22, kLilac);
        if (hero.hasEnded)
        {
            button(s, {369, 607, 246, 64}, "撤销结束", Action::Undo);
        }
        button(s, {hero.hasEnded ? 665 : 517, 607, 246, 64}, "确认结束", Action::Confirm, kGold);
        return;
    }
    if (def)
    {
        const auto tip =
            !canUse ? "能量不足" : (targeted(*def) ? "点击金框中的敌人" : "点击右侧按钮打出");
        text(s, {315, 382, 650, 52}, mNames.at(def->id) + "    ·    " + tip, 23, kGold);
        button(s, {24, 391, 127, 53}, "详情", Action::Inspect);
        button(s, {165, 391, 127, 53}, "取消", Action::Cancel);
        if (canUse && !targeted(*def))
        {
            button(s, {1018, 386, 233, 61}, "打出卡牌", Action::Use, kMint);
        }
    }
    else
    {
        text(s, {149, 384, 837, 52}, mMessage.empty() ? "选择一张手牌" : mMessage, 22, kWhite);
        button(s, {1018, 386, 233, 61}, "结束回合", Action::End, kGold);
    }
    const auto start = mHandPage * kPageSize;
    const auto count = std::min(kPageSize, hero.hand.size() - start);
    const int left = 640 - static_cast<int>(count) * 112 + 10;
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& instance = hero.hand[start + i];
        const int x = left + static_cast<int>(i) * 224;
        const int y = mSelected == instance.id ? 448 : 459;
        drawCard(s, instance.definition, x, y, mSelected == instance.id);
        s.buttons.push_back(
            {{x, y, 204, 247}, Action::Select, static_cast<std::uint32_t>(instance.id)});
    }
    pages(s, mHandPage, hero.hand.size(), 539);
}

void Game::drawReward(Screen& s) const
{
    const auto& rewards = mRun.state().rewards;
    text(s, {99, 110, 1082, 63}, "战斗胜利", 46, kGold);
    text(s, {99, 184, 1082, 45}, "选择一张牌加入牌组，或跳过本次奖励", 23);
    for (std::size_t i = 0; i < rewards.size(); ++i)
    {
        const int x = 640 - static_cast<int>(rewards.size()) * 139 + 37 + static_cast<int>(i) * 278;
        drawCard(s, rewards[i], x, 254);
        button(s,
               {x, 520, 204, 58},
               "加入牌组",
               Action::Take,
               kMint,
               static_cast<std::uint32_t>(rewards[i]));
    }
    button(s, {524, 619, 232, 58}, "跳过奖励", Action::Skip);
}

void Game::drawOverlay(Screen& s) const
{
    s.buttons.clear();
    box(s, {0, 0, 1280, 720}, kInk, 234);
    if (mOverlay == Action::Restart)
    {
        text(s, {100, 205, 1080, 63}, "重新开始？", 43, kGold);
        text(s, {100, 284, 1080, 52}, "当前进度会丢失，新旅程将重新洗牌。", 24);
        button(s, {360, 406, 244, 62}, "继续游戏", Action::Close);
        button(s, {676, 406, 244, 62}, "重新开始", Action::NewRun, kRose);
        return;
    }
    if (mOverlay == Action::Inspect)
    {
        const auto& def = card(selected()->definition);
        text(s,
             {150, 65, 980, 65},
             mNames.at(def.id) + "    ·    " + to_string(def.cost) + " 费",
             34,
             kGold);
        text(s, {70, 133, 1140, 398}, detail(def, mPage * 10, 10), 25);
        pages(s, mPage, (def.steps.size() + 1) / 2, 290);
        text(s, {70, 529, 1140, 50}, "消耗的牌将在本场战斗中移出循环", 21, kLilac);
    }
    else
    {
        const auto cards = pile();
        std::string title = "本局牌组";
        if (mOverlay == Action::Draw)
        {
            title = "抽牌堆（不显示顺序）";
        }
        else if (mOverlay == Action::Discard)
        {
            title = "弃牌堆";
        }
        else if (mOverlay == Action::Exhaust)
        {
            title = "已消耗（下场战斗恢复）";
        }
        text(s,
             {100, 92, 1080, 66},
             title + "    ·    " + to_string(cards.size()) + " 张",
             34,
             kGold);
        if (cards.empty())
        {
            text(s, {100, 292, 1080, 65}, "这里还没有牌", 28, kLilac);
        }
        for (auto i = mPage * kPageSize; i < std::min(cards.size(), (mPage + 1) * kPageSize); ++i)
        {
            drawCard(s, cards[i].definition, 90 + static_cast<int>(i % kPageSize) * 224, 214);
        }
        pages(s, mPage, cards.size(), 297);
        text(s,
             {100, 501, 1080, 43},
             "第 " + to_string(mPage + 1) + " / " +
                 to_string(std::max<std::size_t>(1, (cards.size() + 4) / 5)) + " 页",
             22);
    }
    button(s, {510, 605, 260, 63}, "返回", Action::Close, kMint);
}

Screen Game::screen() const
{
    Screen s;
    const auto& state = mRun.state();
    const bool fight = state.phase == RunPhase::Battle;
    box(s, {0, 0, 1280, 720}, kInk);
    sprite(s, {0, fight ? -33 : 0, 1280, 720}, fight ? "arena" : "tower");
    if (!fight)
    {
        box(s, {0, 0, 1280, 720}, kInk, state.phase == RunPhase::Map ? 58 : 160);
    }
    box(s, {0, 0, 1280, 72}, kInk, 242);
    box(s, {0, 71, 1280, 2}, kBorder);
    sprite(s, {23, 12, 48, 48}, "heart");
    text(s, {79, 10, 135, 51}, hp(state.health, state.maxHealth), 25, kWhite);
    if (fight)
    {
        const auto& hero = mRun.battleState()->characters.front();
        button(s, {259, 9, 157, 52}, "抽牌 " + to_string(hero.drawPile.size()), Action::Draw);
        button(s, {434, 9, 157, 52}, "弃牌 " + to_string(hero.discard.size()), Action::Discard);
        button(s, {609, 9, 157, 52}, "消耗 " + to_string(hero.exhausted.size()), Action::Exhaust);
    }
    else
    {
        text(s,
             {234, 10, 308, 52},
             std::string(kHeroes[mHeroIndex].name) + "   /   星露远征",
             22,
             kMint);
    }
    button(s, {900, 9, 178, 52}, "牌组 " + to_string(state.deck.size()), Action::Deck);
    button(s, {1094, 9, 160, 52}, "重新开始", Action::Restart);
    switch (state.phase)
    {
        case RunPhase::Map:
            drawMap(s);
            break;
        case RunPhase::Battle:
            drawBattle(s);
            break;
        case RunPhase::Reward:
            drawReward(s);
            break;
        case RunPhase::Victory:
        case RunPhase::Defeat:
        {
            const bool won = state.phase == RunPhase::Victory;
            text(s, {112, 111, 1056, 86}, won ? "登顶成功" : "远征失败", 57, won ? kGold : kRose);
            sprite(s, {524, 210, 232, 232}, won ? kHeroes[mHeroIndex].sprite : "king");
            text(s,
                 {64, 459, 1152, 55},
                 "抵达第 " + to_string(state.path.size()) + " 层     ·     牌组 " +
                     to_string(state.deck.size()) + " 张",
                 27);
            button(s, {481, 559, 318, 72}, "再来一局", Action::NewRun, kGold);
            break;
        }
    }
    if (mOverlay)
    {
        drawOverlay(s);
    }
    return s;
}
} // namespace milk::viewmodel

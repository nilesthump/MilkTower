#include "milk/viewmodel/Game.hpp"

#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numbers>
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
    const auto& run = localState();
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
    if (online())
    {
        sprite(s, {38, 211, 140, 140}, kHeroes[mAvatars[1]].sprite);
        sprite(s, {95, 311, 166, 166}, kHeroes[mAvatars[0]].sprite);
    }
    else
    {
        sprite(s, {48, 199, 188, 188}, kHeroes[mHeroIndex].sprite);
        if (run.path.empty())
        {
            button(s, {42, 409, 200, 66}, "局域网联机", Action::Lan, kMint);
        }
    }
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
        if (open && (!online() || (mSeat == 0 && !mWaiting)))
        {
            s.buttons.push_back({tile, Action::Route, node.id});
            box(s, {x - 57, y + 73, 114, 5}, kGold);
        }
    }
    if (online())
    {
        box(s, {0, 595, 1280, 125}, kInk, 230);
        box(s, {0, 595, 1280, 3}, kBorder);
        for (std::size_t seat = 0; seat < mAvatars.size(); ++seat)
        {
            const auto& member = mRun.state(seat);
            const auto& avatar = kHeroes[mAvatars[seat]];
            const int x = 24 + 306 * static_cast<int>(seat);
            panel(s, {x, 613, 288, 87}, kBlue, seat == mSeat ? kMint : kBorder);
            sprite(s, {x + 10, 621, 70, 70}, avatar.sprite);
            text(s,
                 {x + 80, 622, 200, 32},
                 std::string(seat == 0 ? "1P  " : "2P  ") + avatar.name +
                     (seat == mSeat ? "  ·  我" : ""),
                 21,
                 seat == mSeat ? kMint : kPaper);
            text(s, {x + 80, 655, 200, 34}, "生命  " + hp(member.health, member.maxHealth), 20);
        }
        const auto hint = mSeat == 0 ? "点击金色地点，为队伍选路" : "等待房主选路";
        text(s, {650, 605, 602, 102}, mNotice.empty() ? hint : mNotice, 25, kGold);
        return;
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

Button handPose(std::uint32_t id, float slot, float lift)
{
    // 同一条圆弧用于静止布局、直接拖动和吸附。屏幕上方为圆弧顶点。
    constexpr float kRadius = 855.0f;
    const float angle = slot * 10.8f;
    const float radians = angle * std::numbers::pi_v<float> / 180;
    const float scale = 0.94f - 0.09f * std::abs(slot) + 0.11f * lift;
    const int w = static_cast<int>(std::lround(204 * scale));
    const int h = static_cast<int>(std::lround(247 * scale));
    const int x = 640 + static_cast<int>(std::lround(kRadius * std::sin(radians)));
    const int y =
        536 + static_cast<int>(std::lround(kRadius * (1 - std::cos(radians)) - 25 * lift));
    return {{x - w / 2, y - h / 2, w, h}, Action::Select, id, angle};
}

void Game::drawHand(Screen& s, const std::vector<BattleCard>& hand, bool playback) const
{
    const auto count = std::min(kVisibleCards, hand.size());
    if (!count)
    {
        return;
    }
    const float middle = mSelected ? static_cast<float>(count / 2) : (count - 1) * 0.5f;
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& instance = hand[(mHandStart + i) % hand.size()];
        const bool active = mSelected == instance.id;
        Screen face;
        drawCard(face, instance.definition, 0, 0, active);
        s.hand.push_back({static_cast<std::uint32_t>(instance.id),
                          static_cast<float>(i) - middle,
                          active,
                          std::move(face.items)});
    }
    // 中间牌压住两侧牌，先画的牌最后命中。
    std::stable_sort(s.hand.begin(),
                     s.hand.end(),
                     [](const HandCard& a, const HandCard& b)
                     {
                         return std::abs(a.slot) > std::abs(b.slot);
                     });
    if (playback)
    {
        return;
    }
    for (const auto& card : s.hand)
    {
        s.buttons.push_back(handPose(card.id, card.slot, card.raised ? 1.0f : 0.0f));
    }
    if (hand.size() > 1)
    {
        button(s, {63, 515, 76, 68}, "<", Action::Previous);
        button(s, {1141, 515, 76, 68}, ">", Action::Next);
    }
    const auto index = (mHandStart + count / 2) % hand.size();
    panel(s, {565, 673, 150, 39}, kInk, kBorder);
    text(s,
         {566, 674, 148, 36},
         "手牌 " + to_string(index + 1) + " / " + to_string(hand.size()),
         18,
         kPaper);
}

namespace
{
// 像素台阶投影贴合地砖，飞行单位的落点仍在地面上。
void shadow(Screen& s, int x, int y, int width, bool airborne)
{
    for (int row = -3; row <= 3; ++row)
    {
        const int half = width * (20 - row * row) / 40;
        box(s, {x - half, y + row * 3 - 1, half * 2, 3}, 0x170f31, airborne ? 60 : 94);
    }
    if (!airborne)
    {
        box(s, {x - width / 3, y - 3, width * 2 / 3, 7}, 0x180f2b, 95);
    }
}

void markTarget(Screen& s, Rect r)
{
    // 留空中央区域，让场地的透视线穿过瞄准标记。
    for (int a : {0, 1})
    {
        for (int b : {0, 1})
        {
            const int x = r.x + a * r.w;
            const int y = r.y + b * r.h;
            box(s, {x - a * 28, y - b * 5, 28, 5}, kGold);
            box(s, {x - a * 5, y - b * 24, 5, 24}, kGold);
        }
    }
}

// 一次标记刚刚绘制的整组节点。死亡后的状态栏不再绑定已消失的精灵。
struct Parts
{
    Screen& screen;
    std::size_t first = screen.items.size();

    void operator()(int actor, ActorPart part)
    {
        for (; first < screen.items.size(); ++first)
        {
            screen.items[first].actor = actor;
            screen.items[first].part = part;
        }
    }
};

void drawEnemies(Screen& s, const BattleState& state, bool boss, bool aim)
{
    Parts tag{s};
    // 先绘制远处的飞行敌人，再绘制近处的地面单位，不改变逻辑目标顺序。
    for (std::size_t n = state.enemies.size(); n > 0; --n)
    {
        const auto i = n - 1;
        const auto& enemy = state.enemies[i];
        if (enemy.body.health == 0)
        {
            continue;
        }
        const bool flying = i == 1;
        const int x = state.enemies.size() == 1 ? 937 : (flying ? 1085 : 840);
        const int floor = flying ? 288 : 354;
        const int size = boss ? 242 : (flying ? 154 : 195);
        const int top = floor - size + (flying ? -15 : 19);
        const int intentY = top - (flying ? 22 : 39);
        const int barWidth = flying ? 168 : 200;
        const int left = x - barWidth / 2;
        const int actor = static_cast<int>(n);
        const Rect bounds{left - 13, intentY - 7, barWidth + 26, floor + 61 - intentY};
        shadow(s, x, floor, flying ? 109 : size - 24, flying);
        tag(actor, ActorPart::Shadow);
        sprite(s, {x - size / 2, top, size, size}, boss ? "king" : (flying ? "bat" : "cap"));
        tag(actor, ActorPart::Body);
        panel(s, {left, intentY, barWidth, 37}, kInk, aim ? kGold : kBorder);
        text(s,
             {left, intentY, barWidth, 36},
             "攻击 " + to_string(enemy.attack) + "   防御 " + to_string(enemy.body.defense),
             19,
             kRose);
        panel(s, {left, floor + 10, barWidth, 38}, kInk, aim ? kGold : kBorder);
        tag(actor, ActorPart::Hud);
        box(s,
            {left + 6, floor + 39, (barWidth - 12) * enemy.body.health / enemy.body.maxHealth, 5},
            kRose);
        tag(actor, ActorPart::HealthBar);
        text(s, {left, floor + 9, barWidth, 31}, hp(enemy.body.health, enemy.body.maxHealth), 19);
        tag(actor, ActorPart::HealthText);
        if (aim)
        {
            markTarget(s, bounds);
            tag(actor, ActorPart::Hud);
            s.buttons.push_back({bounds, Action::Target, static_cast<std::uint32_t>(enemy.id)});
        }
    }
}

bool registered(const BattleState& state, const Character& hero)
{
    return std::ranges::find(state.pending, hero.id, &PendingAction::source) != state.pending.end();
}

const char* choiceStatus(const BattleState& state, const Character& hero)
{
    if (!hero.body.health)
    {
        return "已倒下";
    }
    if (hero.hasEnded)
    {
        return "已结束";
    }
    if (hero.hasSkipped)
    {
        return "已跳过";
    }
    if (registered(state, hero))
    {
        return "已登记";
    }
    if (state.phase == Phase::Grace || hero.hand.empty())
    {
        return "等待";
    }
    return "选牌中";
}

void drawPartner(Screen& s,
                 const BattleState& state,
                 std::size_t seat,
                 const Hero& avatar,
                 bool local)
{
    const auto& hero = state.characters[seat];
    const int x = seat == 0 ? 327 : 116;
    const int floor = seat == 0 ? 325 : 282;
    const int size = seat == 0 ? 192 : 164;
    const int width = 198;
    const int left = x - width / 2;
    const int top = floor + 10;
    const bool alive = hero.body.health > 0;
    const int actor = !alive ? -1 : (seat == 0 ? 0 : 3);
    const auto accent = local ? kMint : kPaper;
    Parts tag{s};
    if (alive)
    {
        shadow(s, x, floor, size * 3 / 4, false);
        tag(actor, ActorPart::Shadow);
        sprite(s, {x - size / 2, floor - size + 7, size, size}, avatar.sprite);
        tag(actor, ActorPart::Body);
    }
    panel(s, {left, top, width, 83}, local ? 0x153546 : kInk, local ? kMint : kBorder);
    text(s,
         {left + 3, top + 2, width - 6, 27},
         std::string(seat == 0 ? "1P " : "2P ") + avatar.name + "  ·  " + choiceStatus(state, hero),
         18,
         alive ? accent : kRose);
    text(s,
         {left + 3, top + 51, width - 6, 28},
         "能量 " + to_string(hero.energy) + "   护盾 " + to_string(hero.body.shields),
         18,
         kLilac);
    tag(actor, ActorPart::Hud);
    text(s, {left, top + 26, width, 25}, hp(hero.body.health, hero.body.maxHealth), 19);
    tag(actor, ActorPart::HealthText);
    box(s,
        {left + 6,
         top + 49,
         static_cast<int>((width - 12LL) * hero.body.health / hero.body.maxHealth),
         4},
        accent);
    tag(actor, ActorPart::HealthBar);
}

void drawSolo(Screen& s, const Character& hero, std::size_t avatarIndex)
{
    Parts tag{s};
    const auto& avatar = kHeroes[avatarIndex];
    shadow(s, 247, 362, avatarIndex == 0 ? 145 : 200, false);
    tag(0, ActorPart::Shadow);
    sprite(s, {131, 139, 232, 232}, avatar.sprite);
    tag(0, ActorPart::Body);
    panel(s, {99, 376, 296, 43}, kInk, kBorder);
    text(s, {100, 376, 84, 43}, avatar.name, 22, kGold);
    box(s, {183, 385, 2, 25}, kBorder);
    text(s,
         {188, 376, 202, 43},
         "能量 " + to_string(hero.energy) + "   护盾 " + to_string(hero.body.shields),
         21,
         kMint);
    tag(0, ActorPart::Hud);
}

void drawConfirmation(Screen& s, bool canUndo, bool waiting, bool confirmed, bool peerConfirmed)
{
    panel(s, {270, 444, 740, 246}, kInk, kBorder);
    const auto title = confirmed ? "已确认，等待队友" : "结束全队回合？";
    const auto tip =
        peerConfirmed ? "队友已确认，双方确认后敌方行动" : "双方确认后弃置剩余手牌，敌方行动";
    text(s, {284, 462, 712, 60}, waiting ? "正在同步" : title, 31, kGold);
    text(s, {284, 521, 712, 42}, tip, 22, kLilac);
    if (waiting)
    {
        return;
    }
    if (canUndo)
    {
        button(s, {369, 607, 246, 64}, "撤销结束", Action::Undo);
    }
    if (!confirmed)
    {
        button(s, {canUndo ? 665 : 517, 607, 246, 64}, "确认结束", Action::Confirm, kGold);
    }
}
} // namespace

void Game::drawBattle(Screen& s, bool playback) const
{
    const auto& state = *mRun.battleState();
    const auto& hero = localHero();
    const bool locked = online() && (mWaiting || !hero.body.health || hero.hasEnded ||
                                     hero.hasSkipped || registered(state, hero));
    const auto* chosen = locked ? nullptr : selected();
    const auto* def = chosen ? &card(chosen->definition) : nullptr;
    const bool canUse = def && def->cost <= hero.energy;
    const auto& node = *mRun.findNode(localState().path.back());
    text(s, {201, 13, 266, 48}, node.name + "   ·   回合 " + to_string(state.turn), 21, kPaper);
    drawEnemies(s, state, node.kind == NodeKind::Boss, !playback && canUse && targeted(*def));
    if (online())
    {
        drawPartner(s, state, 1, kHeroes[mAvatars[1]], mSeat == 1);
        drawPartner(s, state, 0, kHeroes[mAvatars[0]], mSeat == 0);
    }
    else
    {
        drawSolo(s, hero, mHeroIndex);
    }
    if (playback)
    {
        drawHand(s, hero.hand, true);
        return;
    }
    if (state.phase == Phase::Grace)
    {
        if (online())
        {
            drawConfirmation(s,
                             hero.hasEnded && hero.body.health > 0,
                             mWaiting,
                             mConfirmed,
                             mPeerConfirmed);
            return;
        }
        panel(s, {270, 444, 740, 246}, kInk, kBorder);
        text(s, {284, 462, 712, 60}, hero.hasEnded ? "结束本回合？" : "没有可用的手牌", 31, kGold);
        text(s, {284, 521, 712, 42}, "剩余手牌将被弃置，随后敌方行动", 22, kLilac);
        if (hero.hasEnded)
        {
            button(s, {369, 607, 246, 64}, "撤销结束", Action::Undo);
        }
        button(s, {hero.hasEnded ? 665 : 517, 607, 246, 64}, "确认结束", Action::Confirm, kGold);
        return;
    }

    if (locked)
    {
        const auto* tip =
            mWaiting ? "正在同步" : (hero.body.health ? "等待队友行动" : "已倒下，观战中");
        panel(s, {444, 326, 272, 45}, kInk, kBorder);
        text(s, {450, 327, 260, 42}, tip, 21, kPaper);
        if (!mWaiting && hero.body.health)
        {
            button(s,
                   {1089, 630, 175, 59},
                   hero.hasEnded ? "撤销结束" : "结束回合",
                   hero.hasEnded ? Action::Undo : Action::End,
                   kGold);
        }
        drawHand(s, hero.hand, true);
        return;
    }
    if (def)
    {
        const auto tip =
            !canUse ? "能量不足" : (targeted(*def) ? "点击金框中的敌人" : "点击右侧按钮打出");
        panel(s, {444, 326, 272, 45}, kInk, kGold);
        text(s, {450, 327, 260, 42}, tip, 22, kGold);
        button(s, {16, 630, 85, 59}, "详情", Action::Inspect);
        button(s, {109, 630, 85, 59}, "取消", Action::Cancel);
        if (canUse && !targeted(*def))
        {
            button(s, {1089, 630, 175, 59}, "打出卡牌", Action::Use, kMint);
        }
    }
    else
    {
        if (!mMessage.empty())
        {
            const int left = online() ? 444 : 393;
            panel(s, {left, 309, 717 - left, 56}, kInk, kBorder);
            text(s, {left + 8, 311, 701 - left, 50}, mMessage, 20, kWhite);
        }
        if (online())
        {
            button(s, {16, 630, 175, 59}, "跳过本轮", Action::Pass);
        }
        button(s, {1089, 630, 175, 59}, "结束回合", Action::End, kGold);
    }
    drawHand(s, hero.hand, false);
}

void Game::drawReward(Screen& s) const
{
    const auto& rewards = localState().rewards;
    text(s, {99, 110, 1082, 63}, "战斗胜利", 46, kGold);
    if (online() && (mWaiting || mRun.rewarded(mSeat)))
    {
        sprite(s, {529, 199, 222, 222}, kHeroes[mHeroIndex].sprite);
        panel(s, {335, 458, 610, 72}, kInk, kBorder);
        text(s,
             {345, 459, 590, 68},
             mWaiting ? "正在同步" : "选择完成，等待队友领取奖励",
             26,
             kMint);
        return;
    }
    const auto hint = online() && mRun.rewarded(1 - mSeat) ? "队友已选好，请选一张牌或跳过奖励"
                                                           : "选择一张牌加入牌组，或跳过本次奖励";
    text(s, {99, 184, 1082, 45}, hint, 23);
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
    s.hand.clear();
    box(s, {0, 0, 1280, 720}, kInk, 234);
    if (mOverlay == Action::Restart || mOverlay == Action::Leave)
    {
        text(s, {100, 205, 1080, 63}, online() ? "离开房间？" : "重新开始？", 43, kGold);
        text(s,
             {100, 284, 1080, 52},
             online() ? "离开后双方将结束联机，当前进度会丢失。"
                      : "当前进度会丢失，新旅程将重新洗牌。",
             24);
        button(s, {360, 406, 244, 62}, "继续游戏", Action::Close);
        button(s, {676, 406, 244, 62}, online() ? "返回单机" : "重新开始", Action::NewRun, kRose);
        return;
    }
    if ((mOverlay == Action::Inspect && !selected()) ||
        (mOverlay != Action::Deck && !mRun.battleState()))
    {
        text(s, {100, 300, 1080, 65}, "战场已更新，请返回查看", 28, kLilac);
    }
    else if (mOverlay == Action::Inspect)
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
    return buildScreen(false);
}

Screen Game::battleFrame() const
{
    return !inLobby() && localState().phase == RunPhase::Battle ? buildScreen(true) : Screen{};
}

Screen Game::buildScreen(bool playback) const
{
    Screen s;
    if (inLobby())
    {
        drawLan(s);
        return s;
    }
    const auto& state = localState();
    const auto exitAction = online() ? Action::Leave : Action::Restart;
    const auto* exitTitle = online() ? "离开房间" : "重新开始";
    const bool fight = state.phase == RunPhase::Battle;
    box(s, {0, 0, 1280, 720}, kInk);
    sprite(s, {0, 0, 1280, 720}, fight ? "arena" : "tower");
    if (!fight)
    {
        box(s, {0, 0, 1280, 720}, kInk, state.phase == RunPhase::Map ? 58 : 160);
    }
    if (fight)
    {
        panel(s, {15, 11, 456, 53}, kInk, kBorder);
        if (online())
        {
            text(s,
                 {22, 12, 168, 50},
                 std::string(mSeat ? "2P  " : "1P  ") + kHeroes[mHeroIndex].name + " · 我",
                 21,
                 kMint);
            panel(s, {482, 11, 154, 50}, kInk, kBorder);
            text(s,
                 {484, 12, 150, 48},
                 "第 " + to_string(mRun.battleState()->round) + " 轮",
                 21,
                 kGold);
        }
        else
        {
            sprite(s, {27, 16, 42, 42}, "heart");
            text(s, {68, 12, 124, 50}, hp(state.health, state.maxHealth), 22);
            s.items.back().actor = 0;
            s.items.back().part = ActorPart::HealthText;
        }
        box(s, {197, 22, 2, 31}, kBorder);
        const auto& hero = localHero();
        button(s, {647, 11, 111, 50}, "抽牌 " + to_string(hero.drawPile.size()), Action::Draw);
        button(s, {767, 11, 111, 50}, "弃牌 " + to_string(hero.discard.size()), Action::Discard);
        button(s, {887, 11, 111, 50}, "消耗 " + to_string(hero.exhausted.size()), Action::Exhaust);
        button(s, {1007, 11, 119, 50}, "牌组 " + to_string(state.deck.size()), Action::Deck);
        button(s, {1135, 11, 130, 50}, exitTitle, exitAction);
    }
    else
    {
        box(s, {0, 0, 1280, 72}, kInk, 242);
        box(s, {0, 71, 1280, 2}, kBorder);
        sprite(s, {23, 12, 48, 48}, "heart");
        text(s, {79, 10, 135, 51}, hp(state.health, state.maxHealth), 25, kWhite);
        text(s,
             {234, 10, 308, 52},
             std::string(kHeroes[mHeroIndex].name) +
                 (online() ? "   /   双人远征" : "   /   星露远征"),
             22,
             kMint);
        button(s, {900, 9, 178, 52}, "牌组 " + to_string(state.deck.size()), Action::Deck);
        button(s, {1094, 9, 160, 52}, exitTitle, exitAction);
    }
    switch (state.phase)
    {
        case RunPhase::Map:
            drawMap(s);
            break;
        case RunPhase::Battle:
            drawBattle(s, playback);
            break;
        case RunPhase::Reward:
            drawReward(s);
            break;
        case RunPhase::Victory:
        case RunPhase::Defeat:
        {
            const bool won = state.phase == RunPhase::Victory;
            text(s, {112, 111, 1056, 86}, won ? "登顶成功" : "远征失败", 57, won ? kGold : kRose);
            if (won && online())
            {
                sprite(s, {392, 210, 232, 232}, kHeroes[mAvatars[0]].sprite);
                sprite(s, {656, 210, 232, 232}, kHeroes[mAvatars[1]].sprite);
            }
            else
            {
                sprite(s, {524, 210, 232, 232}, won ? kHeroes[mHeroIndex].sprite : "king");
            }
            text(s,
                 {64, 459, 1152, 55},
                 "抵达第 " + to_string(state.path.size()) + " 层     ·     牌组 " +
                     to_string(state.deck.size()) + " 张",
                 27);
            button(s,
                   {481, 559, 318, 72},
                   online() ? "返回单机" : "再来一局",
                   Action::NewRun,
                   kGold);
            break;
        }
    }
    if (playback)
    {
        s.buttons.clear();
    }
    else if (mOverlay)
    {
        drawOverlay(s);
    }
    else if (online() && state.phase != RunPhase::Map && !mNotice.empty())
    {
        panel(s, {383, 72, 514, 42}, kInk, kGold);
        text(s, {391, 74, 498, 38}, mNotice, 20, kPaper);
    }
    return s;
}
} // namespace milk::viewmodel

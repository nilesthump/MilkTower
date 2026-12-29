#include "ScreenParts.hpp"

#include "milk/core/BattleTypes.hpp"
#include "milk/viewmodel/Game.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace milk::viewmodel
{
using namespace battle;
using std::to_string;
namespace ui
{
void box(Screen& screen, Rect rect, Color tint, int opacity)
{
    screen.items.push_back({Kind::Box, rect, tint, 0, {}, opacity});
}

void text(Screen& screen, Rect rect, std::string value, int size, Color tint)
{
    screen.items.push_back({Kind::Text, rect, tint, size, std::move(value)});
}

void sprite(Screen& screen, Rect rect, std::string name, int opacity)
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

void button(Screen& screen, Rect r, std::string title, Action action, Color tint, std::uint32_t id)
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

namespace
{
// 引用一次攻击的汇总结果。主攻与追击并存时按攻击顺序命名，屏蔽内部步骤号。
std::string attackName(const CardDefinition& card, std::size_t from)
{
    const auto attack = [](const Step& step)
    {
        return std::holds_alternative<Attack>(step);
    };
    const auto total = std::ranges::count_if(card.steps, attack);
    if (total <= 1)
    {
        return "本次攻击";
    }
    const auto n = std::count_if(card.steps.begin(), card.steps.begin() + from, attack);
    if (n == 0)
    {
        return "首轮攻击";
    }
    return n + 1 == total ? "最后一轮攻击" : "第 " + to_string(n + 1) + " 轮攻击";
}

bool multiple(const CardDefinition& card, std::size_t from)
{
    const auto* hit = std::get_if<Attack>(&card.steps.at(from));
    return hit && (hit->hits > 1 || hit->target == Target::AllEnemies);
}

struct Describe
{
    const CardDefinition& card;
    bool full;

    std::string operator()(const Attack& v) const
    {
        const auto hits = to_string(v.hits);
        const auto damage = to_string(v.amount);
        const auto times = v.hits > 1 ? "连续 " + hits + " 次" : "";
        if (v.target == Target::RandomEnemy)
        {
            if (v.hits == 1)
            {
                return full ? "随机对一个存活敌人造成 " + damage + " 点伤害"
                            : "随机单体 " + damage + " 点伤害";
            }
            const bool shared = v.batch == BatchMode::Combined;
            if (!full)
            {
                return hits + (shared ? " 次对同一随机目标各 " : " 次，每次随机单体 ") + damage +
                       " 点";
            }
            return shared ? "随机选择一个存活敌人，" + times + "造成 " + damage + " 点伤害"
                          : "连续攻击 " + hits + " 次，每次随机选择一个存活敌人造成 " + damage +
                                " 点伤害";
        }
        const bool all = v.target == Target::AllEnemies;
        if (!full)
        {
            const auto target = all ? "全体各" : "单体";
            return std::string(target) + (v.hits > 1 ? "连续 " + hits + " 次，每次 " : " ") +
                   damage + " 点伤害";
        }
        return times + (all ? "对所有敌人各造成 " : "对单体造成 ") + damage + " 点伤害";
    }
    std::string operator()(Draw v) const
    {
        return "抽 " + to_string(v.count) + " 张牌";
    }
    std::string operator()(Heal v) const
    {
        return std::string(full ? "自身恢复 " : "恢复 ") + to_string(v.amount) + " 点生命值";
    }
    std::string operator()(Shield v) const
    {
        return full ? "自身获得 " + to_string(v.count) + " 层护盾，每层抵挡一次伤害"
                    : "获得 " + to_string(v.count) + " 层护盾";
    }
    std::string operator()(GainEnergy v) const
    {
        const auto who = v.isTeam ? (full ? "全队存活角色各" : "全队各") : (full ? "自身" : "");
        return std::string(who) + "恢复 " + to_string(v.amount) + " 点能量";
    }
    std::string operator()(Drain v) const
    {
        const auto attack = attackName(card, v.attackIndex);
        if (!full)
        {
            return attack + "实际伤害等量回血";
        }
        return "自身恢复等同于" + attack + "实际伤害总和的生命值";
    }
    std::string operator()(KillReward v) const
    {
        const auto attack = attackName(card, v.attackIndex);
        const auto prefix = !full && attack == "本次攻击" ? std::string{} : attack;
        return prefix + "击杀敌人后，" + (*this)(GainEnergy{v.amount});
    }
};
} // namespace

bool targeted(const CardDefinition& definition)
{
    return std::ranges::any_of(definition.steps,
                               [](const Step& step)
                               {
                                   const auto* hit = std::get_if<Attack>(&step);
                                   return hit && hit->target == Target::Selected;
                               });
}

namespace
{
std::string requirement(const CardDefinition& card, const StepRule& rule, bool full)
{
    switch (rule.condition)
    {
        case Condition::Always:
            return {};
        case Condition::Applied:
            return "关联效果生效后";
        case Condition::Damaged:
        case Condition::Killed:
        {
            const auto attack = attackName(card, rule.from);
            const auto prefix = !full && attack == "本次攻击" ? std::string{} : attack;
            return prefix + (rule.condition == Condition::Damaged ? "造成伤害后" : "击杀敌人后");
        }
        case Condition::TargetLost:
            return "目标失效时";
        case Condition::Drawn:
            return "抽到牌后";
        case Condition::Restored:
            return "实际恢复生命值后";
        case Condition::Wounded:
            return full ? "自身生命值未满时" : "生命值未满时";
        case Condition::Shielded:
            return full ? "自身有护盾时" : "有护盾时";
    }
    return {};
}

bool once(const CardDefinition& card, std::size_t index)
{
    if (const auto* reward = std::get_if<KillReward>(&card.steps[index]))
    {
        return multiple(card, reward->attackIndex);
    }
    if (card.rules.empty())
    {
        return false;
    }
    const auto& rule = card.rules[index];
    return (rule.condition == Condition::Damaged || rule.condition == Condition::Killed) &&
           multiple(card, rule.from);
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

std::string stepText(const CardDefinition& card, std::size_t index, bool expanded)
{
    const auto body = std::visit(Describe{card, expanded}, card.steps[index]);
    const auto prefix =
        card.rules.empty() ? std::string{} : requirement(card, card.rules[index], expanded);
    auto line = prefix.empty() ? body : prefix + "，" + body;
    if (once(card, index))
    {
        line += expanded ? "。每次出牌最多触发一次" : "（限一次）";
    }
    return expanded ? line + "。" : line;
}

void illustration(Screen& screen, Rect rect, const CardDefinition& card)
{
    // 本地插图以定义 ID 查找。只有规则包的新卡沿用通用图标，牌名和描述始终来自目录。
    box(screen, rect, kBlue);
    const int side = rect.h * 3 / 4;
    sprite(screen,
           {rect.x + (rect.w - side) / 2, rect.y + (rect.h - side) / 2, side, side},
           icon(card));
    sprite(screen, rect, "card." + to_string(static_cast<std::uint32_t>(card.id)));
}
} // namespace ui

using namespace ui;
namespace
{
void summary(Screen& s, const CardDefinition& def, int x, int y)
{
    // 分行排版，长条件只缩小本行。完整步骤和每步的执行阶段可在详情中查看。
    constexpr std::size_t kRows = 5;
    const auto count = std::min(kRows, def.steps.size());
    const int h = 100 / static_cast<int>(count);
    y += (100 - h * static_cast<int>(count)) / 2;
    bool deferred = false;
    for (std::size_t i = 0; i < count; ++i)
    {
        auto line = i + 1 == kRows && def.steps.size() > kRows ? "…" : stepText(def, i, false);
        const bool delayed = std::holds_alternative<Attack>(def.steps[i]) ||
                             (!def.rules.empty() && def.rules[i].timing == StepTiming::Delayed);
        if (i == 0 || (delayed && !deferred))
        {
            line = (delayed ? "结算  " : "即时  ") + line;
        }
        deferred |= delayed;
        // 两行能容纳完整短句时，按语义换行，避免把能量、次数和数值拆开。
        const auto comma = line.find("，");
        if (count <= 2 && comma != std::string::npos)
        {
            line.replace(comma, std::string_view("，").size(), "\n");
        }
        text(s, {x, y, 184, h}, std::move(line), 17, deferred ? kInk : 0x075749);
        y += h;
    }
}
} // namespace

void Game::drawCard(Screen& s, DefinitionId id, int x, int y, bool active) const
{
    const auto& def = card(id);
    const Color tint =
        mSetup.loadouts.empty() ? (targeted(def) ? kGold : 0xa6d9ff) : kDeckTints[mHeroIndex];
    if (active)
    {
        panel(s, {x - 6, y - 6, 216, 259}, kWhite, kMint);
    }
    panel(s, {x, y, 204, 247}, kPaper, active ? kWhite : tint);
    illustration(s, {x + 6, y + 6, 192, 96}, def);
    panel(s, {x + 10, y + 10, 124, 28}, tint, kInk);
    text(s, {x + 10, y + 9, 124, 28}, "消耗 " + to_string(def.cost) + " 点能量", 16, kInk);
    if (def.exhaust || def.kind != ActionKind::Card)
    {
        const auto type = def.kind == ActionKind::Potion  ? "药水"
                          : def.kind == ActionKind::Skill ? "技能"
                          : def.kind == ActionKind::Relic ? "遗物"
                                                          : "消耗";
        box(s, {x + 144, y + 10, 50, 27}, kInk, 232);
        text(s, {x + 144, y + 10, 50, 27}, type, 17, kRose);
    }
    box(s, {x + 6, y + 102, 192, 36}, kInk);
    box(s, {x + 6, y + 138, 192, 3}, tint);
    text(s, {x + 14, y + 101, 176, 37}, mNames.at(id), 23, tint);
    summary(s, def, x + 10, y + 141);
}
} // namespace milk::viewmodel

#include "ScreenParts.hpp"

#include "milk/core/BattleTypes.hpp"
#include "milk/viewmodel/Game.hpp"

#include <algorithm>
#include <string>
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

struct Describe
{
    std::string operator()(const Attack& v) const
    {
        return std::string{v.target == Target::Selected      ? "单体伤害 "
                           : v.target == Target::RandomEnemy ? "随机伤害 "
                                                             : "全体伤害 "} +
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

namespace
{
std::string requirement(const StepRule& rule, bool expanded)
{
    const auto source = expanded ? "第 " + to_string(rule.from + 1) + " 步" : std::string{};
    switch (rule.condition)
    {
        case Condition::Always:
            return {};
        case Condition::Applied:
            return source + "生效后";
        case Condition::Damaged:
            return source + (expanded ? "造成实际伤害后" : "扣血后");
        case Condition::Killed:
            return source + "击杀后";
        case Condition::TargetLost:
            return source + "目标失效时";
        case Condition::Drawn:
            return source + "抽到牌后";
        case Condition::Restored:
            return source + "回血后";
        case Condition::Wounded:
            return expanded ? "自身生命未满时" : "受伤时";
        case Condition::Shielded:
            return expanded ? "自身有护盾时" : "有盾时";
    }
    return {};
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
    const auto body = std::visit(Describe{}, card.steps[index]);
    const auto prefix =
        card.rules.empty() ? std::string{} : requirement(card.rules[index], expanded);
    return prefix.empty() ? body : prefix + (expanded ? "，" : " ") + body;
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
    const int h = std::min(30, 100 / static_cast<int>(count));
    y += (100 - h * static_cast<int>(count)) / 2;
    for (std::size_t i = 0; i < count; ++i)
    {
        auto line = i + 1 == kRows && def.steps.size() > kRows ? "…" : stepText(def, i, false);
        text(s, {x, y, 184, h}, std::move(line), 19, kInk);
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
    panel(s, {x + 10, y + 10, 37, 37}, tint, kInk);
    text(s, {x + 10, y + 9, 37, 37}, to_string(def.cost), 24, kInk);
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

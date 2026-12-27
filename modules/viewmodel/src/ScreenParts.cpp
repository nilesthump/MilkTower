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
    else if ((card.exhaust || card.kind != ActionKind::Card) && start + count >= card.steps.size())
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
} // namespace ui

using namespace ui;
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
    if (def.kind != ActionKind::Card)
    {
        const auto type = def.kind == ActionKind::Potion
                              ? "药水"
                              : (def.kind == ActionKind::Skill ? "技能" : "遗物");
        text(s, {x + 139, y + 11, 55, 40}, type, 18, kPaper);
    }
    text(s, {x + 12, y + 83, 180, 39}, mNames.at(id), 25, kInk);
    box(s, {x + 22, y + 121, 160, 2}, 0xcbab82);
    text(s, {x + 8, y + 124, 188, 115}, detail(def, 0, 5), 19, kInk);
}

} // namespace milk::viewmodel

#include "milk/viewmodel/Game.hpp"

#include "ScreenParts.hpp"
#include "milk/application/Run.hpp"
#include "milk/application/World.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace milk::viewmodel
{
using namespace ui;
using application::NodeKind;

using std::to_string;
using namespace battle;

Button handPose(std::uint32_t id, float slot, float lift)
{
    // 同一条圆弧用于静止布局、直接拖动和吸附。屏幕上方为圆弧顶点。
    constexpr float kRadius = 1065.0f;
    const float angle = slot * 10.0f;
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
                          std::move(face.items),
                          targeted(card(instance.definition)),
                          card(instance.definition).cost <= localHero().energy});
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
        button(s, {63, 494, 76, 65}, "<", Action::Previous);
        button(s, {1141, 494, 76, 65}, ">", Action::Next);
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

struct EnemyArt
{
    const char* sprite;
    const char* name;
};

EnemyArt enemyArt(Species species)
{
    switch (species)
    {
        case Species::Mushroom:
            return {"cap", "蘑菇"};
        case Species::Bat:
            return {"bat", "蝙蝠"};
        case Species::King:
            return {"king", "王冠首领"};
        case Species::Beetle:
            return {"beetle", "苔甲虫"};
        case Species::Moth:
            return {"moth", "雷翼蛾"};
        case Species::Lantern:
            return {"lantern", "灯笼菌"};
    }
    return {"", "未知敌人"};
}

std::string intentText(const BattleState& state, const Enemy& enemy)
{
    const auto plan = battle::intent(state, enemy);
    const auto amount = to_string(plan.amount);
    switch (plan.move)
    {
        case EnemyMove::Attack:
            return "攻击 " + amount;
        case EnemyMove::Charge:
            return "蓄力 · 下回合重击 " + amount;
        case EnemyMove::Heavy:
            return "重击 " + amount;
        case EnemyMove::ShieldAlly:
            return "为同伴加 " + amount + " 层护盾";
    }
    return {};
}

std::string stats(const Enemy& enemy)
{
    auto value =
        "防御 " + to_string(enemy.body.defense) + "  护盾 " + to_string(enemy.body.shields);
    if (enemy.rainShield)
    {
        value += "  阵雨开场 +1";
    }
    if (std::ranges::any_of(enemy.body.reactions,
                            [](const ReactionRule& rule)
                            {
                                return rule.kind == ReactionKind::Counter && rule.remaining > 0;
                            }))
    {
        value += "  反击";
    }
    return value;
}

void drawEnemies(Screen& s, const BattleState& state, bool aim, bool legacy, bool boss)
{
    Parts tag{s};
    // 先画后排。战位只决定景深，不决定怪物的外形、意图和飞行属性。
    for (std::size_t n = state.enemies.size(); n > 0; --n)
    {
        const auto i = n - 1;
        const auto& enemy = state.enemies[i];
        if (enemy.body.health == 0)
        {
            continue;
        }
        const bool back = i != 0;
        // 旧规则包没有物种字段，重放时沿用当时的外观映射。
        const auto species =
            legacy ? (boss ? Species::King : (back ? Species::Bat : Species::Mushroom))
                   : enemy.species;
        const bool flying = isFlying(species);
        const auto art = enemyArt(species);
        const int x = state.enemies.size() == 1 ? 937 : (back ? 1100 : 838);
        const int floor = back ? 304 : 354;
        const int size = species == Species::King ? 210 : (back ? 132 : 172);
        const int hover = flying ? (back ? 34 : 42) : 0;
        const int top = floor - size - hover;
        const int intentY = std::max(76, top - 60);
        const int barWidth = back ? 220 : 232;
        const int left = x - barWidth / 2;
        const int actor = static_cast<int>(n);
        const Rect bounds{left - 9, intentY - 5, barWidth + 18, floor + 55 - intentY};
        shadow(s, x, floor, flying ? size * 2 / 3 : size - 24, flying);
        tag(actor, ActorPart::Shadow);
        sprite(s, {x - size / 2, top, size, size}, art.sprite);
        s.items.back().hover = hover;
        tag(actor, ActorPart::Body);
        panel(s, {left, intentY, barWidth, 54}, kInk, aim ? kGold : kBorder);
        text(s,
             {left + 5, intentY + 1, barWidth - 10, 28},
             std::string(art.name) + "  " + intentText(state, enemy),
             18,
             kRose);
        text(s, {left + 5, intentY + 27, barWidth - 10, 24}, stats(enemy), 16, kLilac);
        panel(s, {left, floor + 10, barWidth, 38}, kInk, aim ? kGold : kBorder);
        tag(actor, ActorPart::Hud);
        box(s,
            {left + 6,
             floor + 39,
             static_cast<int>((barWidth - 12LL) * enemy.body.health / enemy.body.maxHealth),
             5},
            kRose);
        tag(actor, ActorPart::HealthBar);
        text(s, {left, floor + 9, barWidth, 31}, hp(enemy.body.health, enemy.body.maxHealth), 19);
        tag(actor, ActorPart::HealthText);
        const Rect drop{bounds.x, bounds.y, bounds.w, floor + 8 - bounds.y};
        s.dropTargets.push_back({drop, Action::Target, static_cast<std::uint32_t>(enemy.id)});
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
    const auto count = state.characters.size();
    // 三人以上固定前二后三。镜头、切换控制权与阵亡都不能打乱战位。
    const bool compact = count > 2;
    const bool back = compact && seat >= 2;
    const int rowCount = static_cast<int>(count) - 2;
    const int rearX = 221 + (rowCount - 1 - 2 * (static_cast<int>(seat) - 2)) * 72;
    const int x = back ? rearX : (seat == 0 ? 327 : 116);
    const int floor = compact ? (back ? 174 : 337) : (seat == 0 ? 325 : 282);
    const int size = compact ? (back ? 102 : 100) : (seat == 0 ? 192 : 164);
    const int width = back ? 138 : 198;
    const int height = compact ? (back ? 59 : 70) : 83;
    const int font = compact ? (back ? 15 : 17) : 18;
    const int line = (height - 6) / 3;
    const int left = x - width / 2;
    const int top = floor + 10;
    const bool alive = hero.body.health > 0;
    const int actor = !alive ? -1 : (seat == 0 ? 0 : static_cast<int>(seat) + 2);
    const auto accent = local ? kMint : kPaper;
    Parts tag{s};
    if (alive)
    {
        shadow(s, x, floor, size * 3 / 4, false);
        tag(actor, ActorPart::Shadow);
        sprite(s, {x - size / 2, floor - size, size, size}, avatar.sprite);
        tag(actor, ActorPart::Body);
    }
    panel(s, {left, top, width, height}, local ? 0x153546 : kInk, local ? kMint : kBorder);
    text(s,
         {left + 3, top + 2, width - 6, line},
         std::string("#") + to_string(seat + 1) + " " + avatar.name + (back ? " " : "  ·  ") +
             choiceStatus(state, hero),
         font,
         alive ? accent : kRose);
    text(s,
         {left + 3, top + 5 + 2 * line, width - 6, line},
         "能量 " + to_string(hero.energy) + "   护盾 " + to_string(hero.body.shields),
         font,
         kLilac);
    tag(actor, ActorPart::Hud);
    text(s,
         {left, top + 1 + line, width, line},
         hp(hero.body.health, hero.body.maxHealth),
         font + 1);
    tag(actor, ActorPart::HealthText);
    box(s,
        {left + 6,
         top + 1 + 2 * line,
         static_cast<int>((width - 12LL) * hero.body.health / hero.body.maxHealth),
         compact ? 3 : 4},
        accent);
    tag(actor, ActorPart::HealthBar);
}

void drawSolo(Screen& s, const Character& hero, std::size_t avatarIndex)
{
    Parts tag{s};
    const auto& avatar = kHeroes[avatarIndex];
    shadow(s, 247, 362, avatarIndex == 0 ? 145 : 200, false);
    tag(0, ActorPart::Shadow);
    sprite(s, {131, 130, 232, 232}, avatar.sprite);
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

void battleHeader(Screen& s,
                  const Character& hero,
                  std::size_t members,
                  std::size_t player,
                  std::size_t avatar,
                  std::uint64_t round,
                  std::size_t deckSize,
                  bool online)
{
    const auto exitAction = online ? Action::Leave : Action::Restart;
    panel(s, {15, 11, 456, 53}, kInk, kBorder);
    if (members > 1)
    {
        text(s,
             {22, 12, 168, 50},
             to_string(player + 1) + "P  " + kHeroes[avatar].name + " · 我",
             21,
             kMint);
        panel(s, {482, 11, 154, 50}, kInk, kBorder);
        text(s, {484, 12, 150, 48}, "第 " + to_string(round) + " 轮", 21, kGold);
    }
    else
    {
        sprite(s, {27, 16, 42, 42}, "heart");
        text(s, {68, 12, 124, 50}, hp(hero.body.health, hero.body.maxHealth), 22);
        s.items.back().actor = 0;
        s.items.back().part = ActorPart::HealthText;
    }
    box(s, {197, 22, 2, 31}, kBorder);

    button(s, {647, 11, 111, 50}, "抽牌 " + to_string(hero.drawPile.size()), Action::Draw);
    button(s, {767, 11, 111, 50}, "弃牌 " + to_string(hero.discard.size()), Action::Discard);
    button(s, {887, 11, 111, 50}, "消耗 " + to_string(hero.exhausted.size()), Action::Exhaust);
    button(s, {1007, 11, 119, 50}, "牌组 " + to_string(deckSize), Action::Deck);
    button(s, {1135, 11, 130, 50}, "设置", exitAction);
}

void drawSelection(Screen& s, const CardDefinition& def, bool canUse)
{
    const auto tip =
        !canUse ? "能量不足" : (targeted(def) ? "点击金框中的敌人" : "点击右侧按钮打出");
    panel(s, {444, 326, 272, 45}, kInk, kGold);
    text(s, {450, 327, 260, 42}, tip, 22, kGold);
    button(s, {16, 630, 85, 59}, "详情", Action::Inspect);
    button(s, {109, 630, 85, 59}, "取消", Action::Cancel);
    if (canUse && !targeted(def))
    {
        button(s, {1089, 630, 175, 59}, "打出卡牌", Action::Use, kMint);
    }
}

void drawTurnActions(Screen& s, const std::string& message, bool party)
{
    if (!message.empty())
    {
        const int left = party ? 444 : 393;
        panel(s, {left, 309, 717 - left, 56}, kInk, kBorder);
        text(s, {left + 8, 311, 701 - left, 50}, message, 20, kWhite);
    }
    if (party)
    {
        button(s, {16, 630, 175, 59}, "跳过本轮", Action::Pass);
    }
    button(s, {1089, 630, 175, 59}, "结束回合", Action::End, kGold);
}

void drawConfirmation(Screen& s,
                      bool canUndo,
                      bool waiting,
                      bool confirmed,
                      bool peerConfirmed,
                      bool online)
{
    panel(s, {270, 444, 740, 246}, kInk, kBorder);
    const auto* title = online ? (confirmed ? "已确认，等待队友" : "结束全队回合？")
                               : (canUndo ? "结束本回合？" : "没有可用的手牌");
    const auto* tip = !online         ? "剩余手牌将被弃置，随后敌方行动"
                      : peerConfirmed ? "队友已确认，双方确认后敌方行动"
                                      : "双方确认后弃置剩余手牌，敌方行动";
    text(s, {284, 462, 712, 60}, waiting ? "正在同步" : title, 31, kGold);
    text(s, {284, 521, 712, 42}, tip, 22, kLilac);
    text(s, {284, 562, 712, 33}, "5 秒后自动结束", 19, kPaper);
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

void Game::drop(std::uint32_t instance, std::uint32_t target)
{
    const auto current = screen();
    const auto card = std::ranges::find(current.hand, instance, &HandCard::id);
    if (card == current.hand.end() || !current.battle ||
        !std::ranges::any_of(current.buttons,
                             [instance](const Button& b)
                             {
                                 return b.action == Action::Select && b.id == instance;
                             }))
    {
        return;
    }
    if (!card->affordable)
    {
        mMessage = "能量不足";
        mSelected.reset();
        return;
    }
    if (card->needsTarget != (target != 0) ||
        (target &&
         std::ranges::find(current.dropTargets, target, &Button::id) == current.dropTargets.end()))
    {
        mMessage = "目标失效，请重新选择";
        mSelected.reset();
        return;
    }
    dispatch({ports::Choice::Play, instance, target});
    // 与普通点按相同，只在真实出牌后让存档观察器检查提交结果。
    mProgress.observe(mRun, mRoom);
}

void Game::drawBattle(Screen& s, bool playback) const
{
    const auto& state = *mRun.battleState();
    const auto& hero = localHero();
    battleHeader(s,
                 hero,
                 mRun.seats(),
                 mRoom.seat(),
                 mHeroIndex,
                 state.round,
                 localState().deck.size(),
                 online());
    const bool locked = mRun.seats() > 1 && (mWaiting || !hero.body.health || hero.hasEnded ||
                                             hero.hasSkipped || registered(state, hero));
    const auto* chosen = locked ? nullptr : selected();
    const auto* def = chosen ? &card(chosen->definition) : nullptr;
    const bool canUse = def && def->cost <= hero.energy;
    const auto& node = *mRun.findNode(localState().path.back());
    text(s, {201, 13, 266, 48}, node.name + "   ·   回合 " + to_string(state.turn), 21, kPaper);
    drawEnemies(s,
                state,
                !playback && canUse && targeted(*def),
                !mRun.economy().enabled,
                node.kind == NodeKind::Boss);
    const auto rain =
        application::rainRemaining(mRun.world(), mRun.floor(), localState().path.size() - 1);
    // 多角色时让出战位切换列，顶部联机通知拥有更高显示优先级。
    const bool party = mRun.seats() > 1;
    if (!online() || mNotice.empty())
    {
        if (rain)
        {
            const auto r = party ? Rect{428, 68, 282, 25} : Rect{428, 130, 282, 37};
            box(s, r, kInk, 220);
            text(s, r, "湿地 · 阵雨剩 " + to_string(rain) + " 个节点", 18, kMint);
        }
        if (hero.attackBonus > 0)
        {
            const auto r = party ? Rect{428, 93, 282, 25} : Rect{428, 171, 282, 37};
            box(s, r, kInk, 220);
            text(s, r, "装备 · 每张牌首波伤害 +" + to_string(hero.attackBonus), 18, kGold);
        }
    }
    if (mRun.seats() > 1)
    {
        for (auto i = mRun.seats(); i > 0; --i)
        {
            const auto seat = i - 1;
            const auto avatar = seat < mAvatars.size() ? mAvatars[seat] : seat;
            drawPartner(s, state, seat, kHeroes[avatar % kHeroes.size()], mSeat == seat);
        }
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
        drawConfirmation(s,
                         hero.hasEnded && hero.body.health > 0,
                         mWaiting,
                         mConfirmed,
                         mPeerConfirmed,
                         online());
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
        drawSelection(s, *def, canUse);
    }
    else
    {
        drawTurnActions(s, mMessage, mRun.seats() > 1);
    }
    drawHand(s, hero.hand, false);
}

} // namespace milk::viewmodel

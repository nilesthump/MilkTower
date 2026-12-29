#include "milk/viewmodel/Game.hpp"

#include "ScreenParts.hpp"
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
using namespace ui;

using application::RunPhase;
using std::to_string;

namespace
{
void drawSummary(Screen& s,
                 const application::RunState& state,
                 const std::vector<std::size_t>& avatars,
                 bool online,
                 std::size_t floor)
{
    const bool won = state.phase == RunPhase::Victory;
    text(s, {112, 111, 1056, 86}, won ? "登顶成功" : "远征失败", 57, won ? kGold : kRose);
    if (won)
    {
        const int count = static_cast<int>(avatars.size());
        const int stride = std::min(264, 1180 / std::max(1, count));
        const int size = std::min(232, stride - 12);
        int x = 640 - (stride * (count - 1) + size) / 2;
        for (auto avatar : avatars)
        {
            sprite(s, {x, 326 - size / 2, size, size}, kHeroes[avatar].sprite);
            x += stride;
        }
    }
    else
    {
        sprite(s, {524, 210, 232, 232}, "king");
    }
    text(s,
         {64, 459, 1152, 55},
         "抵达第 " + to_string(floor) + " 层     ·     牌组 " + to_string(state.deck.size()) +
             " 张",
         27);
    button(s, {481, 559, 318, 72}, online ? "返回单机" : "再来一局", Action::NewRun, kGold);
}

void runHeader(Screen& s, const application::RunState& state, std::size_t avatar, bool online)
{
    const auto exitAction = online ? Action::Leave : Action::Restart;
    box(s, {0, 0, 1280, 720}, kInk, state.phase == RunPhase::Map ? 58 : 160);
    box(s, {0, 0, 1280, 72}, kInk, 242);
    box(s, {0, 71, 1280, 2}, kBorder);
    sprite(s, {23, 12, 48, 48}, "heart");
    text(s, {79, 10, 135, 51}, hp(state.health, state.maxHealth), 25, kWhite);
    text(s,
         {234, 10, 308, 52},
         std::string(kHeroes[avatar].name) + (online ? "   /   双人远征" : "   /   星露远征"),
         22,
         kMint);
    button(s, {900, 9, 178, 52}, "牌组 " + to_string(state.deck.size()), Action::Deck);
    button(s, {1094, 9, 160, 52}, "设置", exitAction);
}
void drawControl(Screen& s, const application::Run& run)
{
    text(s, {110, 124, 1060, 55}, "分配角色  ·  点击转交", 33, kGold);
    for (std::size_t i = 0; i < run.seats(); ++i)
    {
        const auto owner = run.controllers()[i];
        const int y = 193 + static_cast<int>(i) * 76;
        button(s,
               {385, y, 510, 62},
               to_string(i + 1) + "  " + kHeroes[run.avatars()[i]].name + "    " +
                   to_string(owner + 1) + "P",
               Action::Assign,
               owner ? kBlue : kMint,
               static_cast<unsigned>(i));
    }
    button(s, {510, 605, 260, 63}, "返回", Action::Close, kMint);
}

void drawSettings(Screen& s, bool online, bool rehost)
{
    text(s, {100, 51, 1080, 63}, "设置", 43, kGold);
    text(s,
         {100, 328, 1080, 52},
         online ? "返回单机后，对方可以接管队伍或等待你重新加入。"
                : "重新开始会丢失当前进度，新旅程将重新洗牌。",
         24);
    button(s, {360, 406, 244, 62}, "继续游戏", Action::Close);
    button(s, {676, 406, 244, 62}, online ? "返回单机" : "重新开始", Action::NewRun, kRose);
    button(s, {rehost ? 360 : 518, 490, 244, 62}, "本局牌组", Action::Deck);
    if (rehost)
    {
        button(s, {676, 490, 244, 62}, "用此进度开房", Action::Rehost, kMint);
    }
}

void pileHeader(Screen& s, Action view, std::size_t count)
{
    std::string title = "本局牌组";
    if (view == Action::Draw)
    {
        title = "抽牌堆（不显示顺序）";
    }
    else if (view == Action::Discard)
    {
        title = "弃牌堆";
    }
    else if (view == Action::Exhaust)
    {
        title = "已消耗（下场战斗恢复）";
    }
    text(s, {100, 92, 1080, 66}, title + "    ·    " + to_string(count) + " 张", 34, kGold);
    if (!count)
    {
        text(s, {100, 292, 1080, 65}, "这里还没有牌", 28, kLilac);
    }
}

} // namespace

void Game::drawReward(Screen& s) const
{
    const auto& rewards = localState().rewards;
    const auto boss = mRun.findNode(localState().path.back())->kind == application::NodeKind::Boss;
    auto title = std::string("战斗胜利");
    if (mRun.economy().enabled)
    {
        title += "   每位玩家 +" +
                 to_string(boss ? mRun.economy().bossGold : mRun.economy().battleGold) + " 金";
    }
    text(s, {99, 127, 1082, 56}, title, 43, kGold);
    if (mRun.seats() > 1 && (mWaiting || mRun.rewarded(mSeat)))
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
    const auto hint = mRun.seats() == 2 && mRun.rewarded(1 - mSeat)
                          ? "队友已选好，请选一张牌或跳过奖励"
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

void Game::inspectCard(Screen& s, battle::DefinitionId id) const
{
    const auto& def = card(id);
    const auto page = mOverlay.top().page;
    const auto accent = kDeckTints[mHeroIndex];
    text(s,
         {150, 65, 980, 65},
         mNames.at(def.id) + "    ·    消耗 " + to_string(def.cost) + " 点能量",
         34,
         accent);
    panel(s, {105, 153, 500, 260}, kInk, accent);
    illustration(s, {115, 163, 480, 240}, def);
    const auto policy =
        def.targetLoss == battle::TargetLoss::Retarget
            ? "目标失效时改选首个存活敌人。若没有目标且卡牌尚未生效，返还卡牌和消耗的能量。"
        : def.targetLoss == battle::TargetLoss::Consume
            ? "目标失效时不返还卡牌和消耗的能量。"
            : "若目标失效且卡牌尚未生效，返还卡牌和消耗的能量。";
    if (targeted(def))
    {
        text(s, {103, 416, 504, 58}, policy, 19, kLilac);
    }
    text(s, {103, 478, 504, 38}, "行动优先级  " + to_string(def.priority), 20, kGold);
    // 从卡头推导时序，跨页也保留首个延迟步骤后的结算状态。
    bool deferred = false;
    const auto first = page * kPageSize;
    const auto end = std::min(first + kPageSize, def.steps.size());
    const int top = 330 - static_cast<int>(end - first) * 36;
    for (std::size_t i = 0; i < end; ++i)
    {
        deferred |= std::holds_alternative<battle::Attack>(def.steps[i]) ||
                    (!def.rules.empty() && def.rules[i].timing == battle::StepTiming::Delayed);
        if (i < first)
        {
            continue;
        }
        const int y = top + static_cast<int>(i - first) * 72;
        box(s, {633, y, 540, 64}, kBlue);
        const auto tint = deferred ? kGold : kMint;
        box(s, {633, y, 4, 64}, tint);
        text(s, {641, y, 64, 64}, deferred ? "结算" : "即时", 19, tint);
        text(s, {709, y, 456, 64}, stepText(def, i, true), 20);
    }
    pages(s, page, def.steps.size(), 290);
    if (def.exhaust || def.kind != battle::ActionKind::Card)
    {
        text(s, {70, 529, 1140, 50}, "消耗的牌将在本场战斗中移出循环", 21, kRose);
    }
}

void Game::drawPile(Screen& s) const
{
    const auto cards = pile();
    const auto count = std::max<std::size_t>(1, (cards.size() + kPageSize - 1) / kPageSize);
    const auto page = std::min(mOverlay.top().page, count - 1);
    pileHeader(s, mOverlay.top().action, cards.size());
    for (auto i = page * kPageSize; i < std::min(cards.size(), (page + 1) * kPageSize); ++i)
    {
        const int x = 90 + static_cast<int>(i % kPageSize) * 224;
        drawCard(s, cards[i].definition, x, 214);
        s.buttons.push_back({{x, 214, 204, 247},
                             Action::InspectPile,
                             static_cast<std::uint32_t>(cards[i].definition)});
    }
    if (!cards.empty())
    {
        text(s, {100, 160, 1080, 44}, "点击卡牌查看详情", 21, kLilac);
    }
    pages(s, page, cards.size(), 297);
    text(s,
         {100, 501, 1080, 43},
         "第 " + to_string(page + 1) + " / " + to_string(count) + " 页",
         22);
}

void Game::drawOverlay(Screen& s) const
{
    s.buttons.clear();
    s.hand.clear();
    box(s, {0, 0, 1280, 720}, kInk, 234);
    if (mOverlay == Action::Inventory || mOverlay == Action::Treasures ||
        mOverlay == Action::RemoveCard || mOverlay == Action::GearShop)
    {
        drawEquipment(s);
        return;
    }
    if (mOverlay == Action::Wallet)
    {
        drawWallet(s);
        return;
    }
    if (mOverlay == Action::Control)
    {
        drawControl(s, mRun);
        return;
    }
    if (mOverlay == Action::Restart || mOverlay == Action::Leave)
    {
        s.settingsPanel = true;
        drawSettings(s, online(), canRehost());
        return;
    }
    if (mOverlay == Action::InspectPile)
    {
        inspectCard(s, mOverlay.top().definition);
    }
    else if ((mOverlay == Action::Inspect && !selected()) ||
             (mOverlay != Action::Deck && !mRun.battleState()))
    {
        text(s, {100, 300, 1080, 65}, "战场已更新，请返回查看", 28, kLilac);
    }
    else if (mOverlay == Action::Inspect)
    {
        inspectCard(s, selected()->definition);
    }
    else
    {
        drawPile(s);
    }
    button(s, {510, 605, 260, 63}, "返回", Action::Close, kMint);
}

void Game::drawSeats(Screen& s) const
{
    const auto phase = mRun.state().phase;
    const bool battle = phase == RunPhase::Battle;
    const auto& owners = mRun.controllers();
    const auto total = std::ranges::count(owners, mRoom.seat());
    if (total < 2 && (mRoom.seat() || mRun.seats() < 3 || phase != RunPhase::Map))
    {
        return;
    }
    const int y = battle ? 122 : 80;
    int row = 0;
    const int left = battle ? 470 : 391;
    int x = left;
    for (std::size_t i = 0; i < mRun.seats(); ++i)
    {
        const bool mine = owners[i] == mRoom.seat();
        if (mine && total > 1)
        {
            std::string name = kHeroes[mAvatars[i]].name;
            if (mRun.state(i).rewardConfirmed || mRun.state(i).confirmed)
            {
                name += " 好";
            }
            button(s,
                   battle ? Rect{x, y + 37 * row++, 145, 34} : Rect{x, y, 92, 42},
                   name,
                   Action::SwitchSeat,
                   i == mSeat ? kMint : kBlue,
                   static_cast<unsigned>(i));
            if (!battle)
            {
                x += 99;
            }
        }
    }
    if (battle && total > 1 && mRun.battleState()->phase == battle::Phase::Choosing && !mWaiting)
    {
        button(s, {15, 573, 178, 44}, "全部结束", Action::EndAll, kBlue);
    }
    if (online() && !mRoom.seat() && phase == RunPhase::Map && !mWaiting)
    {
        button(s, {706, 10, 181, 50}, "分配角色", Action::Control);
    }
}

Screen Game::screen() const
{
    auto result = buildScreen(false);
    result.portraits = mRoom.pictures();
    return result;
}

Screen Game::battleFrame() const
{
    return !inLobby() && localState().phase == RunPhase::Battle ? buildScreen(true) : Screen{};
}

Screen Game::buildScreen(bool playback) const
{
    Screen s;
    s.exitRequested = mExit;
    if (mPageState != Page::Playing && !inLobby())
    {
        drawPreparation(s);
        return s;
    }
    if (inLobby())
    {
        drawLan(s);
        return s;
    }
    const auto& state = localState();

    s.online = online();
    s.battle = state.phase == RunPhase::Battle;
    box(s, {0, 0, 1280, 720}, kInk);
    sprite(s, {0, 0, 1280, 720}, s.battle ? "arena" : "tower");
    if (!s.battle)
    {
        runHeader(s, state, mHeroIndex, online());
    }
    switch (state.phase)
    {
        case RunPhase::Map:
            drawMap(s);
            break;
        case RunPhase::Battle:
            s.ambience = mRun.findNode(state.path.back())->kind == application::NodeKind::Boss
                             ? Ambience::Boss
                             : Ambience::Battle;
            drawBattle(s, playback);
            break;
        case RunPhase::Shop:
        case RunPhase::Story:
            drawOptions(s);
            break;
        case RunPhase::Reward:
            s.ambience = Ambience::Reward;
            drawReward(s);
            break;
        case RunPhase::Victory:
        case RunPhase::Defeat:
            s.ambience = state.phase == RunPhase::Victory ? Ambience::Victory : Ambience::Defeat;
            drawSummary(s,
                        state,
                        mAvatars,
                        online(),
                        mRun.economy().enabled ? mRun.floor() : state.path.size());
            break;
    }
    if (!playback && mRun.seats() > 1 && state.phase != RunPhase::Victory &&
        state.phase != RunPhase::Defeat)
    {
        drawSeats(s);
    }
    if (playback)
    {
        s.buttons.clear();
    }
    else if (mOverlay)
    {
        s.overlayStart = s.items.size();
        drawOverlay(s);
    }
    else if (online() && state.phase != RunPhase::Map && !mNotice.empty())
    {
        const int y = s.battle ? 72 : state.phase == RunPhase::Reward ? 575 : 655;
        panel(s, {383, y, 514, 42}, kInk, kGold);
        text(s, {391, y + 2, 498, 38}, mNotice, 20, kPaper);
    }
    if (!playback && (mProgress.blocked() || mRoom.blocked() || !mProgress.error().empty()))
    {
        const bool error = !mProgress.error().empty();
        if (mProgress.blocked() || mRoom.blocked())
        {
            s.buttons.clear();
            s.hand.clear();
        }
        panel(s, {276, 298, 728, 104}, kInk, kGold);
        text(s,
             {284, 303, 515, 90},
             error ? "存档失败  " + mProgress.error() : "正在等待存档确认",
             22,
             kPaper);
        if (error)
        {
            button(s, {814, 320, 166, 60}, "重试", Action::RetrySave, kMint);
        }
    }
    return s;
}
} // namespace milk::viewmodel

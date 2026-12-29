#include "ScreenParts.hpp"
#include "milk/viewmodel/Game.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

namespace milk::viewmodel
{
using namespace ui;
using application::RoomPhase;
using std::to_string;

namespace
{
application::PartyDraft initialDraft(const application::RunSetup& rules, std::size_t count)
{
    application::PartyDraft draft;
    auto preview = rules;
    preview.styles.clear();
    preview.avatars.clear();
    for (std::size_t i = 0; i < count; ++i)
    {
        preview.avatars.push_back(i % rules.mode.avatarCount);
        draft.styles.push_back(application::selectedLoadout(preview, i)->id);
    }
    draft.avatars = std::move(preview.avatars);
    return draft;
}
std::string cardList(const Names& names, const std::vector<battle::DefinitionId>& cards)
{
    std::map<battle::DefinitionId, int> copies;
    for (auto card : cards)
    {
        ++copies[card];
    }
    std::string result;
    int index = 0;
    for (auto [id, n] : copies)
    {
        if (index)
        {
            result += index % 5 == 0 ? "\n" : "    ";
        }
        result += names.at(id);
        if (n > 1)
        {
            result += " ×" + to_string(n);
        }
        ++index;
    }
    return result;
}
} // namespace
bool Game::prepareButton(Button b)
{
    const auto phase = mRoom.phase();
    const auto action = b.action;
    const bool lobby = phase == RoomPhase::Lobby && !mRoom.draft().avatars.empty();
    if (action == Action::RoomBack && !mRoom.canReconnect() && phase != RoomPhase::Recovering &&
        !mProgress.savingExit())
    {
        if (mPageState == Page::SoloHeroes)
        {
            mPageState = Page::SoloCount;
        }
        else if (lobby && mPageState == Page::LanHeroes && !mRoom.readyToStart())
        {
            mPageState = Page::Members;
        }
        else if (phase == RoomPhase::Connecting)
        {
            lobbyButton({{}, Action::Search});
        }
        else if (phase == RoomPhase::Hosting && !mContinuing)
        {
            mRoom.leave();
            mPageState = Page::HostCount;
        }
        else if (mPageState != Page::Playing || inLobby())
        {
            mRoom.leave();
            mContinuing = false;
            mPageState = Page::Main;
        }
        return true;
    }
    if (phase == RoomPhase::Hosting && action == Action::Invite)
    {
        mRoom.invite(b.id);
        mLobbyError = "已发送邀请，等待对方接受";
        return true;
    }
    if (inLobby() && !lobby)
    {
        return false;
    }
    if (!lobby && mPageState == Page::Playing)
    {
        return false;
    }
    if (mPageState == Page::Main && !lobby)
    {
        if (action == Action::Solo || action == Action::Lan)
        {
            mPageState = action == Action::Solo ? Page::SoloCount : Page::HostCount;
            mPartySize =
                std::max<std::size_t>(mSetup.mode.minCharacters, action == Action::Solo ? 1 : 2);
        }
        else if (action == Action::Search)
        {
            mPageState = Page::Members;
            lobbyButton(b);
        }
        else if (action == Action::Exit)
        {
            mExit = true;
        }
        return true;
    }
    if (!lobby && (mPageState == Page::SoloCount || mPageState == Page::HostCount))
    {
        if (action == Action::TeamSize)
        {
            mPartySize = b.id;
        }
        if (action == Action::DraftNext)
        {
            mLocalDraft = initialDraft(mSetup, mPartySize);
            mDraftSeat = 0;
            if (mPageState == Page::SoloCount)
            {
                mPageState = Page::SoloHeroes;
            }
            else
            {
                mPageState = Page::Members;
                mPage = 0;
                lobbyButton({{}, Action::Host});
                mRoom.prepare(mLocalDraft);
            }
        }
        return true;
    }
    if (lobby && action == Action::DraftNext)
    {
        mDraftSeat = mRoom.seat();
        mPageState = Page::LanHeroes;
        return true;
    }
    if (action == Action::DraftSeat)
    {
        mDraftSeat = b.id;
        return true;
    }
    if (action == Action::ChooseHero)
    {
        if (lobby && mRoom.seat() && mRoom.readyToStart())
        {
            return true;
        }
        auto preview = mSetup;
        preview.styles.clear();
        preview.avatars = {b.id};
        const auto* kit = application::selectedLoadout(preview, 0);
        if (!kit)
        {
            return true;
        }
        if (lobby)
        {
            mRoom.pick(mDraftSeat, b.id, kit->id, mSetup);
        }
        else
        {
            mLocalDraft.avatars.at(mDraftSeat) = b.id;
            mLocalDraft.styles.at(mDraftSeat) = kit->id;
        }
        return true;
    }
    if (action == Action::Begin && !lobby)
    {
        startParty(false);
        syncRoom();
        return true;
    }
    return !lobby;
}

void Game::drawPreparation(Screen& s) const
{
    sprite(s, {0, 0, 1280, 720}, "tower");
    box(s, {0, 0, 1280, 720}, kInk, 155);
    const bool lan = mRoom.phase() == RoomPhase::Lobby;
    if (!lan && mPageState == Page::Main)
    {
        panel(s, {335, 35, 610, 646}, kInk, kBorder);
        sprite(s, {563, 51, 154, 154}, "logo");
        text(s, {365, 213, 550, 53}, "奶 塔", 40, kGold);
        int y = 280;
        auto entry = [&](std::string label, Action action, Color color = kBlue)
        {
            button(s, {421, y, 438, 60}, std::move(label), action, color);
            y += 73;
        };
        if (mProgress.latest())
        {
            entry("继续上次远征", Action::Resume, kMint);
        }
        if (mSetup.mode.minParticipants == 1)
        {
            entry("单人游戏", Action::Solo, kGold);
        }
        if (mSetup.mode.maxParticipants >= 2 && mSetup.mode.maxCharacters >= 2)
        {
            entry("局域网联机", Action::Lan);
            entry("加入游戏", Action::Search);
        }
        entry("退出游戏", Action::Exit);
        if (!mMessage.empty())
        {
            text(s, {220, 675, 840, 38}, mMessage, 18, kRose);
        }
        return;
    }
    button(s, {39, 26, 156, 56}, "返回", Action::RoomBack);
    if (!lan && (mPageState == Page::SoloCount || mPageState == Page::HostCount))
    {
        const bool host = mPageState == Page::HostCount;
        panel(s, {169, 136, 942, 443}, kInk, kBorder);
        text(s,
             {191, 165, 898, 75},
             host ? "局域网联机   /   设置角色总数" : "单人游戏   /   设置角色数量",
             36,
             kGold);
        text(s,
             {180, 240, 920, 60},
             host ? "两位玩家轮流分配战位，各自控制自己的角色"
                  : "你可以控制全部角色，逐个选择角色和流派",
             23,
             kLilac);
        const auto minimum = std::max<std::size_t>(host ? 2 : 1, mSetup.mode.minCharacters);
        const auto maximum = std::min<std::size_t>(kHeroes.size(), mSetup.mode.maxCharacters);
        for (auto i = minimum; i <= maximum; ++i)
        {
            const int x = 640 - (static_cast<int>(maximum - minimum + 1) * 140) / 2 +
                          140 * static_cast<int>(i - minimum);
            button(s,
                   {x + 6, 325, 128, 80},
                   to_string(i),
                   Action::TeamSize,
                   mPartySize == i ? kMint : kBlue,
                   static_cast<unsigned>(i));
        }
        button(s,
               {453, 463, 374, 73},
               host ? "创建房间" : "下一步  ·  选角",
               Action::DraftNext,
               kGold);
        return;
    }
    const auto& draft = lan ? mRoom.draft() : mLocalDraft;
    const bool members = lan && mPageState != Page::LanHeroes;
    const auto player = mRoom.seat();
    auto preview = mSetup;
    preview.avatars = draft.avatars;
    preview.styles = draft.styles;
    preview.controllers.clear();
    preview.seats = draft.avatars.size();
    text(s,
         {200, 18, 880, 64},
         members            ? "确认房间成员和战位"
         : draft.continuing ? "恢复本局阵容"
                            : "选择角色和流派",
         34,
         kGold);
    const int width = std::min(269, 1100 / static_cast<int>(preview.seats));
    for (std::size_t i = 0; i < preview.seats; ++i)
    {
        const auto owner = lan ? i % 2 : 0;
        preview.controllers.push_back(owner);
        const auto left =
            640 - width * static_cast<int>(preview.seats) / 2 + width * static_cast<int>(i);
        Rect rect{left + 4, 101, width - 8, 65};
        auto label = to_string(i + 1) + "  " + (lan ? (owner == player ? "我" : "队友") : "战位");
        if (!members || draft.continuing)
        {
            label += "  " + std::string(kHeroes[preview.avatars[i]].name);
        }
        if (!members && owner == player)
        {
            button(s,
                   rect,
                   label,
                   Action::DraftSeat,
                   i == mDraftSeat ? kMint : kBlue,
                   static_cast<unsigned>(i));
        }
        else
        {
            panel(s, rect, kInk, kBorder);
            text(s, rect, label, 21, owner == player ? kMint : kLilac);
        }
    }
    if (members)
    {
        panel(s, {252, 217, 776, 290}, kInk, kBorder);
        text(s,
             {270, 249, 740, 69},
             player ? "1P  房主     ·     2P  我" : "1P  我（房主）    ·     2P  队友",
             32,
             kMint);
        text(s,
             {270, 344, 740, 108},
             draft.continuing ? "沿用存档的角色、牌组和钱包"
                              : "两位玩家已连接，按上方战位分工选角\n每位玩家一票，平票时跟随房主",
             24,
             kPaper);
        button(s,
               {436, 558, 408, 71},
               draft.continuing ? "确认并查看存档阵容" : "确认战位，开始选角",
               Action::DraftNext,
               kGold);
        return;
    }
    for (std::size_t i = 0; i < mSetup.mode.avatarCount; ++i)
    {
        const int x = 149 + static_cast<int>(i) * 201;
        const bool chosen = draft.avatars.at(mDraftSeat) == i;
        const Rect tile{x, 184, 180, 172};
        panel(s, tile, chosen ? kBlue : kInk, chosen ? kGold : kBorder);
        sprite(s, {x + 29, 187, 122, 122}, kHeroes[i].sprite);
        text(s, {x, 308, 180, 41}, kHeroes[i].name, 22, kDeckTints[i]);
        if (!(player && mRoom.readyToStart()) && !draft.continuing &&
            (mSetup.mode.allowDuplicates || std::ranges::count(draft.avatars, i) == 0))
        {
            s.buttons.push_back({tile, Action::ChooseHero, static_cast<unsigned>(i)});
        }
    }
    const auto& kit = *application::selectedLoadout(preview, mDraftSeat);
    panel(s, {122, 369, 1036, 213}, kInk, kBorder);
    text(s,
         {135, 376, 1010, 37},
         kit.name + "   /   " + kit.style + "   ·   流派加成 +" + to_string(kit.bonusGold) + " 金",
         24,
         kGold);
    text(s, {139, 416, 145, 65}, to_string(kit.deck.size()) + " 张牌", 20, kMint);
    text(s, {284, 416, 844, 65}, cardList(mNames, kit.deck), 19);
    text(s, {139, 493, 145, 70}, "奖励候选", 20, kMint);
    text(s, {284, 493, 844, 70}, cardList(mNames, kit.rewards), 19);
    const auto base = mSetup.mode.startingGold;
    const auto bonus = application::openingBonus(preview, player);
    const application::Loadout* source = nullptr;
    for (std::size_t i = 0; i < preview.seats; ++i)
    {
        if (preview.controllers[i] != player)
        {
            continue;
        }
        const auto* candidate = application::selectedLoadout(preview, i);
        if (candidate && candidate->bonusGold == bonus && (!source || candidate->id < source->id))
        {
            source = candidate;
        }
    }
    const auto origin = source ? source->name : std::string{};
    text(s,
         {61, 595, 714, 88},
         draft.continuing
             ? "沿用存档，不再发放开局金币"
             : "我的开局金币  " + to_string(base) + " + " + to_string(bonus) + " = " +
                   to_string(base + bonus) + " 金\n最高加成来自  " + origin + "  ·  只计一次",
         22,
         kMint);
    const bool ready = mRoom.readyToStart();
    if (!lan || (player && !ready) || (!player && ready))
    {
        button(s,
               {802, 606, 353, 67},
               player ? "准备就绪" : "开始远征",
               player ? Action::Ready : Action::Begin,
               kGold);
    }
    else
    {
        text(s, {776, 607, 434, 65}, player ? "已准备，等待房主开始" : "等待队友准备", 24, kGold);
    }
}
} // namespace milk::viewmodel

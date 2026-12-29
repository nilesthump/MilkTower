#include "milk/viewmodel/Game.hpp"

#include "ScreenParts.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <utility>

namespace milk::viewmodel
{
namespace
{
using application::RoomPhase;
constexpr std::uint16_t kPort = 37621;
constexpr std::uint32_t kInk = 0x16152e, kSlate = 0x292747, kGold = 0xffd079, kMint = 0x82efc1,
                        kPaper = 0xfff2d0, kEdge = 0x615a87;
constexpr std::string_view kKeys = "123456789.0";
constexpr std::size_t kPageSize = 4;

std::optional<ports::Endpoint> parseAddress(std::string_view value)
{
    const auto colon = value.find(':');
    const auto ip = value.substr(0, colon);
    unsigned port = kPort;
    auto number = [](std::string_view field, unsigned& out)
    {
        if (field.empty())
        {
            return false;
        }
        const auto* end = field.data() + field.size();
        const auto parsed = std::from_chars(field.data(), end, out);
        return parsed.ec == std::errc{} && parsed.ptr == end;
    };
    if (colon != value.npos && (!number(value.substr(colon + 1), port) || !port || port > 65535))
    {
        return {};
    }
    auto remain = ip;
    for (int i = 0; i < 4; ++i)
    {
        auto dot = remain.find('.');
        auto part = remain.substr(0, dot);
        unsigned octet = 0;
        if ((dot == remain.npos) != (i == 3) || !number(part, octet) || octet > 255 ||
            (part.size() > 1 && part.front() == '0') || (!i && (!octet || octet >= 224)))
        {
            return {};
        }
        if (i != 3)
        {
            remain.remove_prefix(dot + 1);
        }
    }
    return ports::Endpoint{std::string(ip), static_cast<std::uint16_t>(port)};
}

void box(Screen& s, Rect r, std::uint32_t color, int alpha = 255)
{
    s.items.push_back({Kind::Box, r, color, 0, {}, alpha});
}

void text(Screen& s, Rect r, std::string value, int size = 24, std::uint32_t color = kPaper)
{
    s.items.push_back({Kind::Text, r, color, size, std::move(value)});
}

void panel(Screen& s, Rect r, std::uint32_t fill = kInk, std::uint32_t edge = kEdge)
{
    box(s, {r.x + 4, r.y + 5, r.w, r.h}, 0x0b0923, 190);
    box(s, r, edge);
    box(s, {r.x + 3, r.y + 3, r.w - 6, r.h - 6}, fill);
}

void button(Screen& s,
            Rect r,
            std::string title,
            Action action,
            std::uint32_t color = kSlate,
            std::uint32_t id = 0)
{
    panel(s, r, color, color == kSlate ? kEdge : kPaper);
    text(s, r, std::move(title), 23, color == kSlate ? kPaper : kInk);
    s.buttons.push_back({r, action, id});
}

void portrait(Screen& s, int x, std::size_t id, std::string caption, std::uint32_t color)
{
    panel(s, {x - 147, 193, 294, 275}, kSlate, color);
    s.items.push_back({Kind::Sprite, {x - 96, 209, 192, 192}, 0, 0, kHeroes[id].sprite});
    text(s, {x - 143, 405, 286, 49}, caption + "   " + kHeroes[id].name, 24, color);
}

void addressBook(Screen& s,
                 const std::vector<ports::Endpoint>& rooms,
                 std::size_t page,
                 const std::string& address,
                 const std::string& error)
{
    panel(s, {83, 137, 517, 510});
    text(s, {90, 148, 500, 61}, "附近房间", 28, kMint);
    if (rooms.empty())
    {
        text(s, {111, 268, 460, 58}, "正在搜索同一网络的房间…", 24);
        text(s, {110, 327, 462, 90}, "搜索不到时，在右侧输入\n房主设备的局域网地址", 21, 0xc5c1ec);
    }
    for (std::size_t i = 0; i < kPageSize && i + page * kPageSize < rooms.size(); ++i)
    {
        const auto n = i + page * kPageSize;
        const auto& entry = rooms[n];
        if (entry.full)
        {
            text(s,
                 {120, 230 + static_cast<int>(i) * 78, 444, 63},
                 entry.ip + "    房间已满",
                 22,
                 kGold);
            continue;
        }
        button(s,
               {120, 230 + static_cast<int>(i) * 78, 444, 63},
               entry.ip + " : " + std::to_string(entry.port) +
                   (entry.invited ? "   接受邀请" : "    加入"),
               Action::Join,
               entry.invited ? kMint : kSlate,
               static_cast<unsigned>(n));
    }
    if (page)
    {
        button(s, {116, 558, 128, 57}, "上一页", Action::Previous);
    }
    if (rooms.size() > (page + 1) * kPageSize)
    {
        button(s, {438, 558, 128, 57}, "下一页", Action::Next);
    }
    panel(s, {625, 137, 574, 510});
    text(s,
         {640, 146, 544, 37},
         error.empty() ? "输入 IPv4 地址，默认端口 37621" : error,
         20,
         error.empty() ? kPaper : 0xff8694);
    panel(s, {695, 188, 434, 55}, kSlate, kEdge);
    text(s, {700, 190, 424, 49}, address + "_", 25, kGold);
    for (int i = 0; i < 12; ++i)
    {
        button(s,
               {765 + i % 3 * 116, 257 + i / 3 * 74, 100, 58},
               i == 11 ? "删除" : std::string(1, kKeys[i]),
               i == 11 ? Action::Erase : Action::Keypad,
               kSlate,
               i);
    }
    button(s, {675, 479, 73, 58}, ":", Action::Keypad, kSlate, 11);
    button(s, {733, 561, 355, 61}, "直接连接", Action::Connect, kGold);
}
} // namespace

void Game::drawLan(Screen& s) const
{
    if (mRoom.phase() == RoomPhase::Lobby && !mRoom.draft().avatars.empty())
    {
        drawPreparation(s);
        return;
    }
    s.items.push_back({Kind::Sprite, {0, 0, 1280, 720}, 0, 0, "tower"});
    box(s, {0, 0, 1280, 720}, kInk, 126);
    const auto phase = mRoom.phase();
    const bool menu = phase == RoomPhase::Menu;
    const bool lost = phase == RoomPhase::Lost;
    const bool join = phase == RoomPhase::Search;
    button(s,
           {37, 31, 161, 58},
           (menu || lost) && !mSetup.economy.enabled ? "返回单机" : "返回",
           Action::RoomBack);
    text(s, {210, 23, 860, 75}, join ? "加入房间" : "局域网远征", 38, kGold);
    if (join)
    {
        addressBook(s, mRoom.rooms(), mPage, mAddress, mLobbyError);
        return;
    }
    panel(s, {187, 127, 906, 525}, kInk);
    if (menu)
    {
        text(s, {195, 148, 890, 42}, "选择角色，与同一网络的队友一起爬塔", 24);
        for (std::size_t i = 0; i < mSetup.mode.avatarCount; ++i)
        {
            const int x = 225 + static_cast<int>(i) * 168;
            const Rect tile{x, 224, 154, 190};
            const bool own = i == mHeroIndex;
            const auto accent = ui::kDeckTints[i];
            panel(s, tile, own ? 0x283751 : kSlate, own ? accent : kEdge);
            s.items.push_back({Kind::Sprite, {x + 13, 230, 128, 128}, 0, 0, kHeroes[i].sprite});
            text(s, {x, 357, 154, 46}, kHeroes[i].name, 23, accent);
            s.buttons.push_back({tile, Action::ChooseHero, static_cast<unsigned>(i)});
        }
        if (!mSetup.loadouts.empty())
        {
            const auto& set = mSetup.loadouts[mHeroIndex];
            text(s,
                 {205, 423, 870, 42},
                 set.name + "   ·   " + set.style,
                 23,
                 ui::kDeckTints[mHeroIndex]);
        }
        button(s, {266, 472, 356, 75}, "创建房间", Action::Host, kGold);
        button(s, {658, 472, 356, 75}, "加入房间", Action::Search, kMint);
        text(s,
             {202, 567, 876, 54},
             "共同选路  ·  各自出牌  ·  共同结算  ·  独立选奖",
             20,
             0xbeb7ed);
        return;
    }
    if (phase == RoomPhase::Recovering)
    {
        text(s,
             {224, 236, 832, 81},
             mRoom.seat() ? "正在重连房主" : "等待原队友重新连接",
             32,
             kGold);
        text(s, {224, 342, 832, 65}, "本局已暂停，30 秒内可直接恢复进度", 23);
        button(s, {442, 480, 396, 74}, "暂停等待", Action::RoomBack, kMint);
        return;
    }
    if (lost)
    {
        text(s, {200, 216, 880, 73}, "联机已暂停", 35, kGold);
        if (mProgress.savingExit())
        {
            s.buttons.clear();
            const auto failed = !mProgress.error().empty();
            text(s, {218, 306, 844, 86}, failed ? mProgress.error() : "正在保存本次远征");
            if (failed)
            {
                button(s, {460, 465, 360, 66}, "重试", Action::RetrySave, kGold);
            }
            return;
        }
        text(s, {220, 296, 840, 84}, mRoom.notice());
        if (mRoom.canReconnect() && mLoader)
        {
            button(s, {460, 553, 360, 60}, "保存并退出", Action::SaveAndExit, kSlate);
        }
        if (mRoom.canReconnect())
        {
            button(s,
                   {351, 382, 578, 62},
                   mRoom.seat() ? "重连房主" : "等待原队友重连",
                   Action::Reconnect,
                   kMint);
        }
        if (mRun.seats() > 1)
        {
            button(s, {249, 460, 361, 73}, "接管全部角色", Action::TakeOver, kMint);
            button(s, {668, 460, 361, 73}, "另开房间", Action::Rehost, kGold);
        }
        else
        {
            button(s, {444, 467, 392, 74}, "重新组队", Action::Lan, kMint);
        }
        return;
    }
    if (phase == RoomPhase::Hosting || phase == RoomPhase::Connecting)
    {
        const bool hosting = phase == RoomPhase::Hosting;
        const auto endpoint = mRoom.local();
        if (mSetup.economy.enabled)
        {
            if (!hosting)
            {
                text(s, {220, 260, 840, 120}, "正在连接房主", 32, kGold);
                return;
            }
            text(s,
                 {215, 142, 850, 58},
                 "等待队友加入    " + endpoint.ip + " : " +
                     std::to_string(endpoint.port ? endpoint.port : kPort),
                 29,
                 kGold);
            text(s,
                 {225, 207, 830, 47},
                 mLobbyError.empty() ? "请队友打开「加入游戏」，你也可以邀请下列玩家" : mLobbyError,
                 22,
                 kMint);
            const auto& candidates = mRoom.rooms();
            if (candidates.empty())
            {
                text(s, {210, 331, 860, 84}, "正在查找同一局域网的玩家…", 24);
            }
            for (std::size_t i = 0; i < kPageSize && i + mPage * kPageSize < candidates.size(); ++i)
            {
                auto n = i + mPage * kPageSize;
                button(s,
                       {322, 266 + static_cast<int>(i) * 70, 636, 59},
                       candidates[n].ip + "      邀请加入",
                       Action::Invite,
                       kSlate,
                       static_cast<unsigned>(n));
            }
            if (mPage)
            {
                button(s, {312, 562, 191, 56}, "上一页", Action::Previous);
            }
            if (candidates.size() > (mPage + 1) * kPageSize)
            {
                button(s, {777, 562, 191, 56}, "下一页", Action::Next);
            }
            return;
        }
        portrait(s, 411, mHeroIndex, hosting ? "1P" : "2P", kMint);
        text(s, {588, 223, 448, 67}, hosting ? "等待队友加入" : "正在连接房主", 30, kGold);
        if (hosting)
        {
            text(s,
                 {582, 298, 460, 57},
                 endpoint.ip.empty()
                     ? "端口 " + std::to_string(endpoint.port ? endpoint.port : kPort)
                     : endpoint.ip + " : " + std::to_string(endpoint.port ? endpoint.port : kPort),
                 26,
                 kMint);
            text(s, {580, 355, 464, 78}, "请队友点击「加入房间」\n或输入本机的局域网地址", 20);
        }
        text(s, {216, 527, 848, 67}, "请保持两台设备连接同一局域网", 23, 0xbeb7ed);
        return;
    }
    const auto team = mRoom.avatars();
    const bool guest = mRoom.seat() != 0;
    const bool ready = mRoom.readyToStart();
    portrait(s, 444, team[0], guest ? "1P · 房主" : "1P · 我", guest ? kPaper : kMint);
    portrait(s, 836, team[1], guest ? "2P · 我" : "2P · 队友", guest ? kMint : kPaper);
    text(s, {550, 290, 180, 68}, "+", 36, kGold);
    if (guest != ready)
    {
        button(s,
               {437, 537, 406, 78},
               guest ? "准备就绪" : "开始远征",
               guest ? Action::Ready : Action::Begin,
               kGold);
    }
    else
    {
        text(s, {220, 537, 840, 78}, guest ? "已准备，等待房主开始" : "等待队友准备", 25, kMint);
    }
}

void Game::drawWallet(Screen& s) const
{
    using std::to_string;
    const auto& policy = mSetup.mode.transfers;
    if (mRun.economy().enabled)
    {
        const auto player = mRun.playerId(mSeat);
        text(s,
             {157, 100, 966, 57},
             "玩家 " + to_string(player + 1) + "  ·  钱包 " + to_string(mRun.balance(mSeat)) +
                 " 金",
             31,
             kGold);
        int y = 170;
        const auto& ledger = mRun.ledger();
        std::size_t index = 0;
        const auto page = mOverlay.top().page;
        for (auto it = ledger.rbegin(); it != ledger.rend(); ++it)
        {
            if (it->player != player || index++ < page * 6 || y >= 440)
            {
                continue;
            }
            text(s,
                 {184, y, 912, 44},
                 std::string(application::goldReason(it->reason)) + "      " +
                     (it->amount >= 0 ? "+" : "") + to_string(it->amount) + "     余额 " +
                     to_string(it->balance),
                 22,
                 kPaper);
            y += 45;
        }
        if (page)
        {
            button(s, {199, 460, 165, 53}, "上一页", Action::Previous);
        }
        if (index > (page + 1) * 6)
        {
            button(s, {908, 460, 165, 53}, "下一页", Action::Next);
        }
        if (!mWaiting && policy.betweenCharacters && mRun.balance(mSeat) > 0 && online())
        {
            for (std::size_t i = 0; i < mRun.seats(); ++i)
            {
                if (mRun.playerId(i) == player)
                {
                    continue;
                }
                bool confirm = mItem == i + 1;
                button(s,
                       {400, 513, 480, 61},
                       std::string(confirm ? "确认赠送给玩家 " : "赠送给玩家 ") +
                           to_string(mRun.playerId(i) + 1) + "    1 金",
                       confirm ? Action::GiveGold : Action::SelectItem,
                       confirm ? kGold : kSlate,
                       static_cast<unsigned>(confirm ? i : i + 1));
                break;
            }
        }
        button(s, {510, 605, 260, 63}, "返回", Action::Close, kMint);
        return;
    }
    text(s, {153, 101, 974, 60}, "金币  ·  " + std::string(kHeroes[mHeroIndex].name), 32, kGold);
    text(s,
         {211, 164, 858, 49},
         "个人  " + to_string(localState().gold) + "      队伍  " + to_string(mRun.teamGold()),
         25,
         kMint);
    if (!mWaiting)
    {
        if (policy.deposit && localState().gold)
        {
            button(s, {303, 232, 324, 59}, "存入队伍  1", Action::Deposit, kMint);
        }
        if (policy.withdraw && mRun.teamGold())
        {
            button(s, {655, 232, 324, 59}, "从队伍取出  1", Action::Withdraw, kGold);
        }
        if (policy.betweenCharacters && localState().gold > 0)
        {
            int y = 318;
            for (std::size_t i = 0; i < mRun.seats(); ++i)
            {
                if (i == mSeat)
                {
                    continue;
                }
                button(s,
                       {361, y, 558, 53},
                       "交给  " + to_string(i + 1) + "  " + kHeroes[mAvatars[i]].name + "     1",
                       Action::GiveGold,
                       kSlate,
                       static_cast<unsigned>(i));
                y += 61;
            }
        }
    }
    button(s, {510, 605, 260, 63}, "返回", Action::Close, kMint);
}

void Game::lobbyButton(Button button)
{
    if (button.action == Action::Lan &&
        (mSetup.mode.maxParticipants < 2 || mSetup.mode.maxCharacters < 2))
    {
        return;
    }
    const auto hero = static_cast<unsigned>(mHeroIndex);
    mLobbyError.clear();
    switch (button.action)
    {
        case Action::SaveAndExit:
            mProgress.saveForExit();
            break;
        case Action::Reconnect:
            mRoom.reconnect();
            break;
        case Action::TakeOver:
            if (mRoom.seat() == 1 && mRun.playerIds().size() == 2)
            {
                auto ids = mRun.playerIds();
                std::swap(ids[0], ids[1]);
                (void)mRun.bindPlayers(std::move(ids));
            }
            mRoom.leave();
            (void)mRun.assign(std::vector<std::size_t>(mRun.seats(), 0));
            mPartySize = mRun.seats();
            focusSeat(0);
            mProgress.takeOver();
            break;
        case Action::Rehost:
            if (mRoom.seat() == 1 && mRun.playerIds().size() == 2)
            {
                auto ids = mRun.playerIds();
                std::swap(ids[0], ids[1]);
                (void)mRun.bindPlayers(std::move(ids));
            }
            mContinuing = true;
            mPage = 0;
            mRoom.host(kPort, ++mSetup.seed, hero, application::rulesChecksum(mSetup));
            if (mRun.economy().enabled)
            {
                mRoom.prepare({mRun.avatars(), mRun.styles(), true});
                mPageState = Page::Members;
            }
            break;
        case Action::Lan:
            connectCatalog();
            if (mRoom.phase() == RoomPhase::Lost)
            {
                resetSolo();
            }
            mRoom.open();
            break;
        case Action::ChooseHero:
            if (button.id < mSetup.mode.avatarCount)
            {
                mHeroIndex = button.id;
            }
            break;
        case Action::Host:
            connectCatalog();
            mRoom.host(kPort, ++mSetup.seed, hero, application::rulesChecksum(mSetup));
            break;
        case Action::Search:
            connectCatalog();
            mAddress.clear();
            mPage = 0;
            mRoom.search(kPort);
            break;
        case Action::Join:
            if (button.id < mRoom.rooms().size() && !mRoom.rooms()[button.id].full)
            {
                mRoom.join(mRoom.rooms()[button.id], hero, application::rulesChecksum(mSetup));
            }
            break;
        case Action::Previous:
            if (mPage)
            {
                --mPage;
            }
            break;
        case Action::Next:
            ++mPage;
            break;
        case Action::Keypad:
            if (mAddress.size() < 21)
            {
                mAddress += button.id < kKeys.size() ? kKeys[button.id] : ':';
            }
            break;
        case Action::Erase:
            if (!mAddress.empty())
            {
                mAddress.pop_back();
            }
            break;
        case Action::Connect:
            if (const auto address = parseAddress(mAddress))
            {
                mRoom.join(*address, hero, application::rulesChecksum(mSetup));
            }
            else
            {
                mLobbyError = "请检查 IPv4 地址和端口";
            }
            break;
        case Action::Ready:
            mRoom.ready();
            break;
        case Action::Begin:
            if (!mRoom.readyToStart() || mRoom.seat())
            {
                break;
            }
            if (!mContinuing)
            {
                startParty(true);
            }
            else
            {
                auto owners = mRun.controllers();
                for (std::size_t i = 0; i < owners.size(); ++i)
                {
                    owners[i] = i % 2;
                }
                (void)mRun.assign(std::move(owners));
            }
            mRoom.begin(mRun, mContinuing ? mProgress.origin() : application::BranchOrigin{});
            mContinuing = false;
            break;
        case Action::RoomBack:
            if (mProgress.savingExit())
            {
                break;
            }
            if (mRoom.phase() == RoomPhase::Recovering)
            {
                mRoom.stopWaiting();
                break;
            }
            if (mSetup.mode.minParticipants > 1)
            {
                mRoom.open();
                break;
            }
            if (mRoom.phase() == RoomPhase::Lost || mRoom.phase() == RoomPhase::Menu)
            {
                if (mRun.seats() > 1)
                {
                    resetSolo();
                }
                else
                {
                    mRoom.leave();
                }
            }
            else
            {
                mRoom.open();
            }
            break;
        default:
            break;
    }
    syncRoom();
}
} // namespace milk::viewmodel

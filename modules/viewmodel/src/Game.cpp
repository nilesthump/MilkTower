#include "milk/viewmodel/Game.hpp"

#include "milk/application/Run.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/ports/Fields.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::viewmodel
{
namespace
{
using namespace battle;
using application::Run;
using application::RunPhase;

Run start(application::RunSetup setup)
{
    if (!setup.mode.avatarCount || setup.mode.avatarCount > kHeroes.size() ||
        setup.mode.minParticipants > 2 || setup.mode.minCharacters > kHeroes.size() ||
        (!setup.mode.allowDuplicates && setup.mode.maxCharacters > setup.mode.avatarCount))
    {
        throw std::invalid_argument("此模式超出客户端的角色或参与者范围");
    }
    if (setup.controllers.empty())
    {
        setup.seats = std::max({setup.seats, setup.mode.minCharacters, setup.mode.minParticipants});
        for (std::size_t i = 0; i < setup.seats; ++i)
        {
            setup.controllers.push_back(i % std::max<std::size_t>(1, setup.mode.minParticipants));
        }
    }
    application::GenerationReport report;
    auto result = Run::create(setup, &report);
    if (auto* run = std::get_if<Run>(&result))
    {
        return std::move(*run);
    }
    throw std::invalid_argument(report.failure + " (seed " + std::to_string(report.seed) + ")");
}

} // namespace

void Game::OverlayStack::push(Action action, DefinitionId definition)
{
    // 只允许三层合法路径。暂停窗口可以打开牌组，任意牌堆可以打开一张牌的详情。
    if (!mLayers.empty())
    {
        const auto parent = top().action;
        const bool paused = parent == Action::Restart || parent == Action::Leave;
        const bool pile = parent == Action::Deck || parent == Action::Draw ||
                          parent == Action::Discard || parent == Action::Exhaust;
        if (!(paused && action == Action::Deck) && !(pile && action == Action::InspectPile))
        {
            return;
        }
    }
    mLayers.push_back({action, 0, definition});
}

void Game::OverlayStack::pop()
{
    if (!mLayers.empty())
    {
        mLayers.pop_back();
    }
}

void Game::OverlayStack::reset()
{
    mLayers.clear();
}

Game::OverlayStack::operator bool() const
{
    return !mLayers.empty();
}

bool Game::OverlayStack::operator==(Action action) const
{
    return !mLayers.empty() && top().action == action;
}

const Game::Overlay& Game::OverlayStack::top() const
{
    return mLayers.back();
}

void Game::OverlayStack::turnPage(bool next)
{
    auto& page = mLayers.back().page;
    if (next)
    {
        ++page;
    }
    else if (page)
    {
        --page;
    }
}

bool Rect::contains(int px, int py) const
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

bool Button::contains(int x, int y) const
{
    if (angle == 0)
    {
        return rect.contains(x, y);
    }
    const float radians = angle * std::numbers::pi_v<float> / 180;
    const float dx = x - rect.x - rect.w * 0.5f;
    const float dy = y - rect.y - rect.h * 0.5f;
    // 屏幕坐标 y 向下。逆旋转到牌面局部坐标，排除包围框的空角。
    return std::abs(dx * std::cos(radians) + dy * std::sin(radians)) <= rect.w * 0.5f &&
           std::abs(dy * std::cos(radians) - dx * std::sin(radians)) <= rect.h * 0.5f;
}

Game::Game(application::RunSetup setup, Names names, ports::Channel channel)
    : mSetup(std::move(setup)),
      mNames(std::move(names)),
      mRun(mSetup.economy.enabled ? Run::unstarted() : start(mSetup)),
      mRoom(std::move(channel))
{
    mPartySize = std::max(mSetup.mode.minCharacters, mSetup.mode.minParticipants);
    mAvatars = mRun.avatars();
    if (mSetup.economy.enabled)
    {
        if (mSetup.loadouts.empty() || mSetup.mode.avatarCount > kHeroes.size() ||
            !mSetup.mode.avatarCount)
        {
            throw std::invalid_argument("无可用的角色流派");
        }
        mPageState = Page::Main;
    }
    else if (mSetup.mode.minParticipants > 1)
    {
        mRoom.open();
    }
    for (const auto& item : mSetup.cards)
    {
        if (!mNames.contains(item.id))
        {
            throw std::invalid_argument("缺少卡牌名称");
        }
    }
}

const Run& Game::run() const
{
    return mRun;
}

std::vector<Beat> Game::takePlayback()
{
    return std::exchange(mPlayback, {});
}

const CardDefinition& Game::card(DefinitionId id) const
{
    return *std::ranges::find(mSetup.cards, id, &CardDefinition::id);
}

const BattleCard* Game::selected() const
{
    if (!mSelected || mRun.state().phase != RunPhase::Battle)
    {
        return nullptr;
    }
    const auto& hand = localHero().hand;
    const auto pos = std::ranges::find(hand, *mSelected, &BattleCard::id);
    return pos == hand.end() ? nullptr : &*pos;
}

void Game::actionAt(int x, int y)
{
    const auto frame = screen();
    for (auto it = frame.buttons.rbegin(); it != frame.buttons.rend(); ++it)
    {
        if (it->contains(x, y))
        {
            handle(*it);
            return;
        }
    }
    if (!mOverlay)
    {
        mSelected.reset();
    }
}

bool Game::rotateHand(int steps)
{
    const auto* state = mRun.battleState();
    if (inLobby() || mProgress.blocked() || mRoom.blocked() || mOverlay || !state ||
        state->phase != Phase::Choosing || mRun.state().phase != RunPhase::Battle)
    {
        return false;
    }
    if (mRun.seats() > 1 &&
        (mWaiting || localHero().hasEnded || localHero().hasSkipped || !localHero().body.health ||
         std::ranges::any_of(state->pending,
                             [&](const auto& a)
                             {
                                 return a.source == localHero().id;
                             })))
    {
        return false;
    }
    const auto count = static_cast<std::int64_t>(localHero().hand.size());
    if (count < 2 || steps % count == 0)
    {
        return false;
    }
    const auto offset = static_cast<std::int64_t>(mHandStart) + steps % count + count;
    mHandStart = static_cast<std::size_t>(offset % count);
    mSelected.reset();
    return true;
}

void Game::back()
{
    if (mPageState != Page::Playing && !inLobby())
    {
        handle({{}, Action::RoomBack});
        return;
    }
    if (inLobby())
    {
        handle({{}, Action::RoomBack});
        return;
    }
    if (mProgress.blocked() || mRoom.blocked())
    {
        return;
    }
    if (mOverlay)
    {
        mOverlay.pop();
        return;
    }
    if (mSelected)
    {
        mSelected.reset();
        return;
    }
    const auto* state = mRun.battleState();
    if (state && state->phase == Phase::Grace && localHero().hasEnded)
    {
        if (!mWaiting)
        {
            handle({{}, Action::Undo});
        }
        return;
    }
    if (!state || state->phase != Phase::Grace)
    {
        mOverlay.push(online() ? Action::Leave : Action::Restart);
    }
}

namespace
{
using ports::Choice;
struct Binding
{
    Action action;
    Choice choice;
};
constexpr std::array kChoices{Binding{Action::Equip, Choice::Equip},
                              Binding{Action::DiscardGear, Choice::DiscardGear},
                              Binding{Action::ConfirmRemoval, Choice::RemoveCard},
                              Binding{Action::BuyGear, Choice::BuyGear},
                              Binding{Action::Refresh, Choice::Refresh},
                              Binding{Action::Choose, Choice::Choose},
                              Binding{Action::ConfirmOption, Choice::ConfirmOption},
                              Binding{Action::UndoOption, Choice::UndoOption},
                              Binding{Action::EndAll, Choice::EndAll},
                              Binding{Action::Assign, Choice::Assign},
                              Binding{Action::Route, Choice::Route},
                              Binding{Action::End, Choice::End},
                              Binding{Action::Pass, Choice::Pass},
                              Binding{Action::Undo, Choice::Undo},
                              Binding{Action::Confirm, Choice::Confirm},
                              Binding{Action::Take, Choice::Take},
                              Binding{Action::Skip, Choice::Skip}};
} // namespace
ports::Intent Game::intentFor(Button button) const
{
    const auto action = button.action;
    if (action == Action::Target || action == Action::Use)
    {
        const auto* card = selected();
        if (!card)
        {
            return {};
        }
        return {Choice::Play,
                static_cast<unsigned>(card->id),
                action == Action::Target ? button.id : 0};
    }
    if (action == Action::GiveGold)
    {
        return {Choice::GiveGold, 1, button.id};
    }
    if (action == Action::Deposit)
    {
        return {Choice::Deposit, 1, static_cast<unsigned>(mSeat)};
    }
    if (action == Action::Withdraw)
    {
        return {Choice::Withdraw, 1, static_cast<unsigned>(mSeat)};
    }
    auto found = std::ranges::find(kChoices, action, &Binding::action);
    if (found != kChoices.end())
    {
        return {found->choice, button.id};
    }
    return {};
}

void Game::dispatch(ports::Intent action)
{
    if (online())
    {
        mRoom.submit(
            action,
            mRun,
            [this](auto seat, auto intent)
            {
                return applyAndPublish(seat, intent);
            },
            mSeat);
    }
    else
    {
        apply(mSeat, action);
    }
    syncRoom();
}

void Game::switchSeat(std::size_t seat)
{
    if (seat == mSeat || seat >= mRun.seats() || mRun.controllers()[seat] != mRoom.seat())
    {
        return;
    }
    if (mRun.state().phase != RunPhase::Battle)
    {
        focusSeat(seat);
        return;
    }
    const auto& battle = *mRun.battleState();
    const auto floor = static_cast<std::size_t>(mRun.completed());
    const auto owners = mRun.controlVersion();
    mHands.at(mSeat) = {floor, battle.window, owners, mSelected, mHandStart};
    focusSeat(seat);
    const auto& saved = mHands.at(seat);
    // 同战场、同操作窗口、同控制权才可恢复，登记过的动作归战斗状态持有。
    if (saved.floor != floor || saved.window != battle.window || saved.ownerVersion != owners ||
        battle.phase != Phase::Choosing || localHero().hand.empty())
    {
        return;
    }
    mHandStart = saved.start % localHero().hand.size();
    mSelected = saved.selected;
    if (!selected())
    {
        mSelected.reset();
    }
}

bool Game::canRehost() const
{
    const auto& state = mRun.state();
    return !online() && mRun.seats() > 1 && mSetup.mode.maxParticipants >= 2 &&
           (mRun.completed() || !state.path.empty() || mRun.economy().enabled) &&
           state.phase != RunPhase::Victory && state.phase != RunPhase::Defeat;
}

void Game::handle(Button button)
{
    if (button.action == Action::Resume)
    {
        mHands = {};
        resume();
        return;
    }
    if (button.action == Action::RetrySave)
    {
        mProgress.retry();
        return;
    }
    if (button.action == Action::Rehost)
    {
        mOverlay.reset();
        mHands = {};
        mSelected.reset();
        connectCatalog();
        lobbyButton(button);
        return;
    }
    if (button.action == Action::RoomBack && mContinuing && mSetup.mode.minParticipants == 1 &&
        std::ranges::count(mRun.controllers(), 0) == static_cast<std::ptrdiff_t>(mRun.seats()))
    {
        // 单机存档临时开房，取消等待不能重建或清空当前战场。
        mContinuing = false;
        mPageState = Page::Playing;
        mRoom.leave();
        syncRoom();
        return;
    }
    if (mSetup.economy.enabled && prepareButton(button))
    {
        return;
    }
    if (inLobby() || button.action == Action::Lan)
    {
        lobbyButton(button);
        return;
    }
    if (button.action == Action::SwitchSeat)
    {
        switchSeat(button.id);
        return;
    }
    if (button.action == Action::TeamSize)
    {
        mPartySize = mPartySize >= std::min<std::size_t>(kHeroes.size(), mSetup.mode.maxCharacters)
                         ? mSetup.mode.minCharacters
                         : mPartySize + 1;
        startParty(false);
        return;
    }
    const auto action = intentFor(button);
    if (action.choice != Choice::Empty)
    {
        dispatch(action);
        if (action.choice == Choice::Equip || action.choice == Choice::DiscardGear ||
            action.choice == Choice::RemoveCard || action.choice == Choice::BuyGear ||
            (action.choice == Choice::GiveGold && mRun.economy().enabled))
        {
            mItem = 0;
            mOverlay.reset();
        }
        return;
    }
    navigate(button);
}
void Game::navigate(Button button)
{
    switch (button.action)
    {
        case Action::ChooseHero:
            if (mRun.state().path.empty() && button.id < mSetup.mode.avatarCount)
            {
                mHeroIndex = button.id;
                startParty(false);
            }
            break;
        case Action::Select:
        {
            if (mSelected == CardId{button.id})
            {
                mSelected.reset();
                break;
            }
            const auto& hand = localHero().hand;
            const auto pos = std::ranges::find(hand, CardId{button.id}, &BattleCard::id);
            if (pos != hand.end())
            {
                const auto index = static_cast<std::size_t>(pos - hand.begin());
                const auto center = std::min(kVisibleCards, hand.size()) / 2;
                mHandStart = (index + hand.size() - center) % hand.size();
                mSelected = pos->id;
            }
            break;
        }
        case Action::Cancel:
        case Action::Close:
            back();
            break;
        case Action::GearShop:
        case Action::Inventory:
        case Action::Treasures:
        case Action::RemoveCard:
            mItem = 0;
            mInventorySeat = mSeat;
            mOverlay.push(button.action);
            break;
        case Action::SelectOwner:
            if (mOverlay && button.id < mRun.seats() &&
                mRun.controllers()[button.id] == mRoom.seat())
            {
                const auto current = mOverlay.top().action;
                focusSeat(button.id);
                mInventorySeat = button.id;
                mItem = 0;
                mOverlay.push(current);
            }
            break;
        case Action::SelectItem:
            mItem = button.id;
            break;
        case Action::Wallet:
            mItem = 0;
            mOverlay.push(button.action);
            break;
        case Action::Control:
        case Action::Deck:
        case Action::Draw:
        case Action::Discard:
        case Action::Exhaust:
        case Action::Leave:
        case Action::Restart:
        case Action::Inspect:
            mOverlay.push(button.action);
            break;
        case Action::InspectPile:
            mOverlay.push(button.action, DefinitionId{button.id});
            break;
        case Action::Previous:
        case Action::Next:
        {
            if (!mOverlay)
            {
                rotateHand(button.action == Action::Next ? 1 : -1);
            }
            else
            {
                mOverlay.turnPage(button.action == Action::Next);
            }
            break;
        }
        case Action::NewRun:
            resetSolo();
            break;
        default:
            break;
    }
}

void Game::startParty(bool lan)
{
    auto setup = mSetup;
    const auto participants = std::max<std::size_t>(lan ? 2 : 1, setup.mode.minParticipants);
    setup.seats = std::clamp(mPartySize,
                             std::max(participants, setup.mode.minCharacters),
                             setup.mode.maxCharacters);
    if (lan)
    {
        setup.seed = mRoom.seed();
    }
    setup.controllers.clear();
    setup.avatars.clear();
    const auto picked = mRoom.avatars();
    for (std::size_t i = 0; i < setup.seats; ++i)
    {
        setup.controllers.push_back(i % participants);
        auto avatar = (lan && i < 2) ? picked[i] : (mHeroIndex + i) % setup.mode.avatarCount;
        if (!setup.mode.allowDuplicates)
        {
            while (std::ranges::find(setup.avatars, avatar) != setup.avatars.end())
            {
                avatar = (avatar + 1) % setup.mode.avatarCount;
            }
        }
        setup.avatars.push_back(avatar);
    }
    if (setup.economy.enabled)
    {
        const auto& draft = lan ? mRoom.draft() : mLocalDraft;
        setup.avatars = draft.avatars;
        setup.styles = draft.styles;
        mProgress.reset();
        mPageState = Page::Playing;
    }
    mRun = start(setup);
    mHands = {};
    mAvatars = mRun.avatars();
    focusSeat(0);
    mMessage.clear();
}
void Game::resetSolo()
{
    mProgress.reset();
    mRoom.leave();
    // 继续旧存档和跟随房主时使用远征的原始规则。退出后，新局回到本机规则包。
    if (mLoader && !mStartingPackage.empty() && mProgress.package() != mStartingPackage)
    {
        auto original = mLoader(mStartingPackage);
        if (original && mProgress.install(mStartingPackage))
        {
            original->first.seed = mSetup.seed;
            mSetup = std::move(original->first);
            mNames = std::move(original->second);
        }
    }
    ++mSetup.seed;
    mPartySize = std::max(mSetup.mode.minCharacters, mSetup.mode.minParticipants);
    mContinuing = false;
    if (mSetup.economy.enabled)
    {
        mRun = Run::unstarted();
        mLocalDraft = {};
        mPageState = Page::Main;
    }
    else
    {
        startParty(false);
    }
    mSeat = 0;
    mMessage.clear();
    mSelected.reset();
    mOverlay.reset();
    mPlayback.clear();
    mHandStart = 0;
    if (mSetup.economy.enabled)
    {
        if (mSetup.loadouts.empty() || mSetup.mode.avatarCount > kHeroes.size() ||
            !mSetup.mode.avatarCount)
        {
            throw std::invalid_argument("无可用的角色流派");
        }
        mPageState = Page::Main;
    }
    else if (mSetup.mode.minParticipants > 1)
    {
        mRoom.open();
    }
    syncRoom();
}

std::vector<BattleCard> Game::pile() const
{
    if (mOverlay == Action::Deck)
    {
        return localState().deck;
    }
    const auto& hero = localHero();
    if (mOverlay == Action::Discard)
    {
        return hero.discard;
    }
    if (mOverlay == Action::Exhaust)
    {
        return hero.exhausted;
    }
    auto cards = hero.drawPile;
    std::ranges::sort(cards, {}, &BattleCard::definition);
    return cards;
}
} // namespace milk::viewmodel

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
using namespace battle;
using application::RunPhase;
using ports::Choice;
void serialize(ports::Fields& f, Impact& i)
{
    f(i.target, i.loss, i.shield, i.died, i.revived, i.hp, i.maxHp);
}
void serialize(ports::Fields& f, Beat& b)
{
    f(b.source, b.impacts, b.heal, b.shields);
}
bool Game::applyAndPublish(std::size_t seat, ports::Intent intent)
{
    const bool accepted = apply(seat, intent);
    if (accepted)
    {
        mRoom.events(ports::pack(mPlayback, mMessage));
    }
    return accepted;
}

bool Game::apply(std::size_t seat, ports::Intent action)
{
    using ports::Choice;
    // 一次意图只重置一次播放队列。“全部结束”可能由前一席触发结算，再结束后续席位。
    mPlayback.clear();
    if (action.choice == Choice::BuyGear)
    {
        return mRun.buyGear(seat, action.object);
    }
    if (action.choice == Choice::Equip)
    {
        return mRun.equip(seat, action.object);
    }
    if (action.choice == Choice::DiscardGear)
    {
        return mRun.discardGear(seat, action.object);
    }
    if (action.choice == Choice::RemoveCard)
    {
        return mRun.removeCard(seat, CardId{action.object});
    }
    if (action.choice == Choice::GiveGold || action.choice == Choice::Deposit ||
        action.choice == Choice::Withdraw)
    {
        using application::ResourceOwner;
        return mRun.transfer(
            seat,
            action.choice == Choice::Withdraw ? ResourceOwner::Team : ResourceOwner::Personal,
            action.choice == Choice::Deposit ? ResourceOwner::Team : ResourceOwner::Personal,
            action.target,
            static_cast<int>(action.object));
    }
    if (action.choice == Choice::Refresh)
    {
        return mRun.refresh(seat);
    }
    if (action.choice == Choice::Choose)
    {
        return mRun.choose(seat, action.object);
    }
    if (action.choice == Choice::ConfirmOption || action.choice == Choice::UndoOption)
    {
        return mRun.confirm(seat, action.choice == Choice::ConfirmOption);
    }
    if (action.choice == Choice::Assign)
    {
        auto owners = mRun.controllers();
        if (action.object >= owners.size())
        {
            return false;
        }
        owners[action.object] = 1 - owners[action.object];
        if (std::ranges::count(owners, 0) == 0 || std::ranges::count(owners, 1) == 0)
        {
            return false;
        }
        return mRun.assign(std::move(owners));
    }
    if (action.choice == Choice::Route)
    {
        const auto hp = mRun.state(seat).health;
        if (!mRun.vote(seat, action.object))
        {
            return false;
        }
        mMessage = mRun.state().phase == RunPhase::Map && mRun.state(seat).health > hp
                       ? "休息后回复 " + std::to_string(mRun.state(seat).health - hp) + " 点生命"
                       : "";
        mHandStart = 0;
        return true;
    }
    if (action.choice == Choice::Take || action.choice == Choice::Skip)
    {
        std::optional<DefinitionId> choice;
        if (action.choice == Choice::Take)
        {
            choice = DefinitionId{action.object};
        }
        if (!mRun.reward(seat, choice))
        {
            return false;
        }
        mMessage = choice ? "已加入牌组  " + mNames.at(*choice) : "已跳过奖励";
        return true;
    }
    if (mRun.state().phase != RunPhase::Battle)
    {
        return false;
    }
    return applyBattle(seat, action);
}
bool Game::applyBattle(std::size_t seat, ports::Intent action)
{
    const auto& state = *mRun.battleState();
    const auto& hero = state.characters.at(seat);
    const auto id = hero.id;
    switch (action.choice)
    {
        case Choice::Play:
        {
            const CardId instance{action.object};
            const auto found = std::ranges::find(hero.hand, instance, &BattleCard::id);
            if (found == hero.hand.end())
            {
                return false;
            }
            const auto name = mNames.at(found->definition);
            std::optional<EnemyId> enemy;
            if (action.target)
            {
                enemy = EnemyId{action.target};
            }
            if (!submit(Play{id, instance, enemy}, seat))
            {
                return false;
            }
            mMessage = name + "  " + mMessage;
            return true;
        }
        case Choice::Pass:
            return submit(Skip{id}, seat);
        case Choice::End:
            return submit(EndTurn{id}, seat);
        case Choice::Undo:
            return submit(UndoEnd{id}, seat);
        case Choice::EndAll:
        {
            const auto owner = mRun.controllers()[seat];
            const auto turn = state.turn;
            bool accepted = false;
            for (std::size_t i = 0; i < mRun.seats(); ++i)
            {
                const auto* current = mRun.battleState();
                if (!current || current->phase != Phase::Choosing || current->turn != turn)
                {
                    break;
                }
                const auto& actor = current->characters[i];
                if (mRun.controllers()[i] == owner && actor.body.health > 0 && !actor.hasEnded)
                {
                    accepted = submit(EndTurn{actor.id}, i) || accepted;
                }
            }
            return accepted;
        }
        case Choice::Timeout:
        case Choice::Confirm:
            return submit(Expire{state.window}, seat);
        default:
            return false;
    }
}

bool Game::online() const
{
    return mRoom.phase() == application::RoomPhase::Active;
}
bool Game::inLobby() const
{
    return !online() && mRoom.phase() != application::RoomPhase::Offline;
}
const application::RunState& Game::localState() const
{
    return mRun.state(mSeat);
}
const Character& Game::localHero() const
{
    return mRun.battleState()->characters.at(mSeat);
}
const application::Room& Game::room() const
{
    return mRoom;
}

void Game::focusSeat(std::size_t seat)
{
    mSeat = seat;
    mHeroIndex = mRun.avatars().at(seat);
    mSelected.reset();
    mHandStart = 0;
    mOverlay.reset();
}
void Game::syncRoom()
{
    if (online())
    {
        mPageState = Page::Playing;
    }
    const auto player = mRoom.seat();
    if (online() || !inLobby())
    {
        mAvatars = mRun.avatars();
        if (mSeat >= mRun.seats() || mRun.controllers()[mSeat] != player)
        {
            const auto& owners = mRun.controllers();
            auto found = std::ranges::find(owners, player);
            if (found != owners.end())
            {
                focusSeat(found - owners.begin());
            }
        }
        mHeroIndex = mAvatars.at(mSeat);
    }
    mNotice = mRoom.notice();
    mWaiting = mRoom.waiting() || mRoom.blocked();
    mConfirmed = mRoom.confirmed(player);
    mPeerConfirmed = mRoom.confirmed(1 - player);
}

void Game::setClock(application::Room::Clock clock)
{
    mRoom.setClock(std::move(clock));
}
bool Game::updateGrace(Screen& before)
{
    if (inLobby() || (!online() && mOverlay) || mRoom.seat() ||
        mRun.state().phase != RunPhase::Battle || mRun.battleState()->phase != Phase::Grace)
    {
        mGraceWindow = 0;
        return false;
    }
    const auto now = mRoom.now();
    auto stamp = mRun.battleState()->window;
    if (mGraceWindow != stamp)
    {
        mGraceWindow = stamp;
        mDeadline = now + std::chrono::seconds(5);
    }
    if (now < mDeadline)
    {
        return false;
    }
    before = battleFrame();
    mGraceWindow = 0;
    dispatch({ports::Choice::Timeout});
    return true;
}

bool Game::step(bool canDeliver, Screen& before)
{
    const auto revision = mRoom.revision();
    const bool wasActive = online();
    if (!mRoom.poll(
            canDeliver,
            mRun,
            mSetup,
            [&](auto seat, auto intent)
            {
                return applyAndPublish(seat, intent);
            },
            [&]
            {
                before = battleFrame();
            }))
    {
        return canDeliver && updateGrace(before);
    }
    if (online() && mRoom.seat())
    {
        auto data = mRoom.takeEvents();
        mPlayback.clear();
        if (!data.empty() && !ports::unpack(data, mPlayback, mMessage))
        {
            mPlayback.clear();
        }
    }
    if (online() && (!wasActive || revision != mRoom.revision()))
    {
        if (!wasActive || mSeat >= mRun.seats() || !mRun.battleState() || !selected() ||
            mRun.battleState()->phase != Phase::Choosing)
        {
            mSelected.reset();
            mHandStart = 0;
        }
        if (mRun.state().phase != RunPhase::Battle || !mPlayback.empty() ||
            (mOverlay == Action::Inspect && !selected()))
        {
            mOverlay.reset();
        }
    }
    syncRoom();
    if (inLobby())
    {
        mPlayback.clear();
        mGraceWindow = 0;
    }
    return true;
}

} // namespace milk::viewmodel

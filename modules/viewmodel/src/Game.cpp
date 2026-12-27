#include "milk/viewmodel/Game.hpp"

#include "milk/application/Run.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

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

Run start(const application::RunSetup& setup)
{
    auto result = Run::create(setup);
    if (auto* run = std::get_if<Run>(&result))
    {
        return std::move(*run);
    }
    throw std::invalid_argument("无效的塔楼地图、敌人或牌组");
}

// 仅保留提交前的战位和生命数据。提交可能直接进入奖励或终局，旧战场仍须播完。
Update
submitWithPlayback(Run& run, const Command& command, std::vector<Beat>& beats, std::size_t seat)
{
    struct Actor
    {
        UnitId id;
        int slot;
        Fighter body;
    };
    const auto& before = *run.battleState();
    const auto& hero = before.characters.at(seat);
    const auto initial = hero.body;
    std::vector<Actor> actors{{before.characters[0].id, 0, before.characters[0].body}};
    for (const auto& enemy : before.enemies)
    {
        actors.push_back({enemy.id, static_cast<int>(actors.size()), enemy.body});
    }
    if (before.characters.size() > 1)
    {
        actors.push_back({before.characters[1].id, 3, before.characters[1].body});
    }
    std::map<ActionId, CharacterId> sources;
    for (const auto& action : before.pending)
    {
        sources.emplace(action.id, action.source);
    }
    const auto actor = [&actors](UnitId id) -> Actor&
    {
        return *std::ranges::find(actors, id, &Actor::id);
    };

    auto result = run.submit(command);
    if (!result.accepted)
    {
        return result;
    }
    const auto first = beats.size();
    bool played = false;
    bool inWave = false;
    for (const auto& event : result.events)
    {
        if (const auto* hit = std::get_if<Hit>(&event))
        {
            const int source = actor(hit->source).slot;
            auto& [id, target, body] = actor(hit->target);
            // 核心在每一波按战位递增发出命中，死亡紧随对应命中。换来源、
            // 战位回绕或步骤结束都会开启新的一拍，反击不会并入群攻。
            if (!inWave || source != beats.back().source ||
                target <= beats.back().impacts.back().target)
            {
                beats.push_back({source, {}});
            }
            body.health -= hit->healthLoss;
            beats.back().impacts.push_back({target,
                                            hit->healthLoss,
                                            hit->shieldSpent,
                                            false,
                                            false,
                                            body.health,
                                            body.maxHealth});
            inWave = true;
            continue;
        }
        if (std::holds_alternative<Died>(event))
        {
            beats.back().impacts.back().died = true;
            continue;
        }
        inWave = false;
        if (const auto* revived = std::get_if<Revived>(&event))
        {
            auto& [id, slot, body] = actor(revived->unit);
            body.health = body.reviveHealth;
            beats.push_back({slot, {{slot, 0, false, false, true, body.health, body.maxHealth}}});
        }
        else if (const auto* step = std::get_if<StepFinished>(&event))
        {
            if (auto it = sources.find(step->action); it != sources.end())
            {
                actor(it->second).body.health += step->result.healthRestored;
            }
        }
        else if (const auto* use = std::get_if<Played>(&event))
        {
            sources.emplace(use->action, use->source);
            played = true;
        }
    }
    if (played && first == beats.size())
    {
        const auto& body = run.battleState()->characters.at(seat).body;
        beats.push_back(
            {seat == 0 ? 0 : 3, {}, body.health - initial.health, body.shields - initial.shields});
    }
    return result;
}

std::string report(const Update& update)
{
    if (update.error == Error::InsufficientEnergy)
    {
        return "能量不足";
    }
    if (update.error != Error::None || !update.accepted)
    {
        return "行动失败，请检查规则或重新开始";
    }
    std::int64_t dealt = 0;
    std::int64_t lost = 0;
    std::int64_t healed = 0;
    std::size_t drawn = 0;
    int shields = 0;
    for (const auto& event : update.events)
    {
        if (const auto* hit = std::get_if<Hit>(&event))
        {
            (std::holds_alternative<EnemyId>(hit->target) ? dealt : lost) += hit->healthLoss;
            shields += hit->shieldSpent;
        }
        else if (const auto* step = std::get_if<StepFinished>(&event))
        {
            healed += step->result.healthRestored;
            drawn += step->result.drawnCards.size();
        }
    }
    std::string result;
    if (dealt)
    {
        result += "  伤害 " + std::to_string(dealt);
    }
    if (lost)
    {
        result += "  受伤 " + std::to_string(lost);
    }
    if (shields)
    {
        result += "  抵挡 " + std::to_string(shields) + " 次";
    }
    if (healed)
    {
        result += "  回复 " + std::to_string(healed);
    }
    if (drawn)
    {
        result += "  抽牌 " + std::to_string(drawn);
    }
    return result;
}
} // namespace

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
      mRun(start(mSetup)),
      mRoom(std::move(channel))
{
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

void Game::tap(int x, int y)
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
    if (mOverlay || !state || state->phase != Phase::Choosing ||
        mRun.state().phase != RunPhase::Battle)
    {
        return false;
    }
    if (online() &&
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
    if (inLobby())
    {
        lobbyButton({{}, Action::RoomBack});
        return;
    }
    if (mOverlay)
    {
        mOverlay.reset();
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
        handle({{}, Action::Undo});
    }
}

bool Game::submit(const Command& command, std::size_t seat)
{
    mPlayback.clear();
    auto result = submitWithPlayback(mRun, command, mPlayback, seat);
    mMessage = report(result);
    if (!result.accepted)
    {
        return false;
    }
    if (mRun.state().phase == RunPhase::Battle && mRun.battleState()->phase == Phase::EnemyTurn)
    {
        mMessage +=
            "   敌方行动" + report(submitWithPlayback(mRun, AdvanceEnemy{}, mPlayback, seat));
    }
    if (seat == mSeat || mRun.state().phase != RunPhase::Battle ||
        mRun.battleState()->phase != Phase::Choosing || !selected())
    {
        mSelected.reset();
        mHandStart = 0;
    }
    return true;
}

void Game::play(std::optional<EnemyId> target)
{
    if (const auto* instance = selected())
    {
        const auto name = mNames.at(instance->definition);
        submit(Play{localHero().id, instance->id, target});
        mMessage = name + "   " + mMessage;
    }
}

void Game::handle(Button button)
{
    if (inLobby() || button.action == Action::Lan)
    {
        lobbyButton(button);
        return;
    }
    if (online())
    {
        using ports::Choice;
        ports::Intent action;
        switch (button.action)
        {
            case Action::Route:
                action = {Choice::Route, button.id};
                break;
            case Action::Target:
            case Action::Use:
                if (!selected())
                {
                    return;
                }
                action = {Choice::Play,
                          static_cast<std::uint32_t>(selected()->id),
                          button.action == Action::Target ? button.id : 0};
                break;
            case Action::End:
                action.choice = Choice::End;
                break;
            case Action::Pass:
                action.choice = Choice::Pass;
                break;
            case Action::Undo:
                action.choice = Choice::Undo;
                break;
            case Action::Confirm:
                action.choice = Choice::Confirm;
                break;
            case Action::Take:
                action = {Choice::Take, button.id};
                break;
            case Action::Skip:
                action.choice = Choice::Skip;
                break;
            default:
                break;
        }
        if (action.choice != Choice::Empty)
        {
            mRoom.submit(action,
                         mRun,
                         [this](auto seat, auto intent)
                         {
                             return apply(seat, intent);
                         });
            syncRoom();
            return;
        }
    }

    const auto* state = mRun.battleState();
    switch (button.action)
    {
        case Action::ChooseHero:
            if (mRun.state().path.empty() && button.id < kHeroes.size())
            {
                mHeroIndex = button.id;
            }
            break;
        case Action::Route:
        {
            const int before = mRun.state().health;
            if (mRun.enter(button.id))
            {
                mPlayback.clear();
                mMessage =
                    mRun.state().phase == RunPhase::Map
                        ? "休息后回复 " + std::to_string(mRun.state().health - before) + " 点生命"
                        : "";
                mHandStart = 0;
            }
            break;
        }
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
        case Action::Target:
            play(EnemyId{button.id});
            break;
        case Action::Use:
            play(std::nullopt);
            break;
        case Action::Cancel:
        case Action::Close:
            back();
            break;
        case Action::End:
            submit(EndTurn{localHero().id});
            break;
        case Action::Undo:
            submit(UndoEnd{localHero().id});
            break;
        case Action::Confirm:
            submit(Expire{state->window});
            break;
        case Action::Take:
        case Action::Skip:
        {
            std::optional<DefinitionId> choice;
            if (button.action == Action::Take)
            {
                choice = DefinitionId{button.id};
            }
            if (mRun.reward(choice))
            {
                mPlayback.clear();
                mMessage = choice ? "已加入牌组  " + mNames.at(*choice) : "已跳过奖励";
            }
            break;
        }
        case Action::Deck:
        case Action::Draw:
        case Action::Discard:
        case Action::Exhaust:
        case Action::Leave:
        case Action::Restart:
        case Action::Inspect:
            mOverlay = button.action;
            mPage = 0;
            break;
        case Action::Previous:
        case Action::Next:
        {
            if (!mOverlay)
            {
                rotateHand(button.action == Action::Next ? 1 : -1);
            }
            else if (button.action == Action::Next)
            {
                ++mPage;
            }
            else if (mPage > 0)
            {
                --mPage;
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

void Game::resetSolo()
{
    mRoom.leave();
    ++mSetup.seed;
    mRun = start(mSetup);
    mSeat = 0;
    mMessage.clear();
    mSelected.reset();
    mOverlay.reset();
    mPlayback.clear();
    mHandStart = 0;
    syncRoom();
}

bool Game::apply(std::size_t seat, ports::Intent action)
{
    using ports::Choice;
    if (action.choice == Choice::Route)
    {
        if (seat || !mRun.enter(action.object))
        {
            return false;
        }
        mMessage.clear();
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
        return mRun.reward(seat, choice);
    }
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

void Game::syncRoom()
{
    if (online() && mRun.seats() == 1)
    {
        auto setup = mSetup;
        setup.seed = mRoom.seed();
        setup.seats = 2;
        mRun = start(setup);
        mSeat = mRoom.seat();
        mAvatars = mRoom.avatars();
        mHeroIndex = mAvatars[mSeat];
        mMessage.clear();
        mSelected.reset();
        mHandStart = 0;
    }
    mNotice = mRoom.notice();
    mWaiting = mRoom.waiting();
    mConfirmed = mRoom.confirmed(mSeat);
    mPeerConfirmed = mRoom.confirmed(1 - mSeat);
}

bool Game::tick(bool canDeliver, Screen& before)
{
    if (!mRoom.poll(canDeliver,
                    mRun,
                    [&](auto seat, auto intent)
                    {
                        before = battleFrame();
                        const bool accepted = apply(seat, intent);
                        if (accepted &&
                            (mRun.state().phase != RunPhase::Battle || !mPlayback.empty() ||
                             (mOverlay == Action::Inspect && !selected())))
                        {
                            mOverlay.reset();
                        }
                        return accepted;
                    }))
    {
        return false;
    }
    syncRoom();
    if (inLobby())
    {
        mPlayback.clear();
    }
    return true;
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

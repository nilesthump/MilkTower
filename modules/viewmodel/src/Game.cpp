#include "milk/viewmodel/Game.hpp"

#include "milk/application/Run.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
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

Game::Game(application::RunSetup setup, Names names)
    : mSetup(std::move(setup)),
      mNames(std::move(names)),
      mRun(start(mSetup))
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
    const auto& hand = mRun.battleState()->characters.front().hand;
    const auto pos = std::ranges::find(hand, *mSelected, &BattleCard::id);
    return pos == hand.end() ? nullptr : &*pos;
}

void Game::tap(int x, int y)
{
    const auto frame = screen();
    for (auto it = frame.buttons.rbegin(); it != frame.buttons.rend(); ++it)
    {
        if (it->rect.contains(x, y))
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

void Game::back()
{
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
    if (state && state->phase == Phase::Grace && state->characters.front().hasEnded)
    {
        submit(UndoEnd{state->characters.front().id});
    }
}

void Game::submit(const Command& command)
{
    auto result = mRun.submit(command);
    mMessage = report(result);
    if (!result.accepted)
    {
        return;
    }
    mSelected.reset();
    mHandPage = 0;
    if (mRun.state().phase == RunPhase::Battle && mRun.battleState()->phase == Phase::EnemyTurn)
    {
        mMessage += "   敌方行动" + report(mRun.submit(AdvanceEnemy{}));
    }
}

void Game::play(std::optional<EnemyId> target)
{
    if (const auto* instance = selected())
    {
        const auto name = mNames.at(instance->definition);
        submit(Play{mRun.battleState()->characters.front().id, instance->id, target});
        mMessage = name + "   " + mMessage;
    }
}

void Game::handle(Button button)
{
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
                mMessage =
                    mRun.state().phase == RunPhase::Map
                        ? "休息后回复 " + std::to_string(mRun.state().health - before) + " 点生命"
                        : "";
                mHandPage = 0;
            }
            break;
        }
        case Action::Select:
            mSelected =
                mSelected == CardId{button.id} ? std::nullopt : std::optional{CardId{button.id}};
            break;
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
            submit(EndTurn{state->characters.front().id});
            break;
        case Action::Undo:
            submit(UndoEnd{state->characters.front().id});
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
                mMessage = choice ? "已加入牌组  " + mNames.at(*choice) : "已跳过奖励";
            }
            break;
        }
        case Action::Deck:
        case Action::Draw:
        case Action::Discard:
        case Action::Exhaust:
        case Action::Restart:
        case Action::Inspect:
            mOverlay = button.action;
            mPage = 0;
            break;
        case Action::Previous:
        case Action::Next:
        {
            auto& page = mOverlay ? mPage : mHandPage;
            if (button.action == Action::Next)
            {
                ++page;
            }
            else if (page > 0)
            {
                --page;
            }
            if (!mOverlay)
            {
                mSelected.reset();
            }
            break;
        }
        case Action::NewRun:
            ++mSetup.seed;
            mRun = start(mSetup);
            mMessage.clear();
            mSelected.reset();
            mOverlay.reset();
            mHandPage = 0;
            break;
    }
}

std::vector<BattleCard> Game::pile() const
{
    if (mOverlay == Action::Deck)
    {
        return mRun.state().deck;
    }
    const auto& hero = mRun.battleState()->characters.front();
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

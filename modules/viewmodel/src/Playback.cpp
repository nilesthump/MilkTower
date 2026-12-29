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
    for (std::size_t i = 1; i < before.characters.size(); ++i)
    {
        actors.push_back(
            {before.characters[i].id, static_cast<int>(i) + 2, before.characters[i].body});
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
            // 直接消费核心提供的波次边界。显式反向命中不会拆波，逐目标结算不会并波。
            if (!inWave || hit->newBeat || source != beats.back().source)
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
        else if (const auto* applied = std::get_if<ReactionApplied>(&event))
        {
            auto& [id, slot, body] = actor(applied->target);
            if (applied->effect == ReactionEffect::Summon)
            {
                body.health = applied->amount;
                beats.push_back(
                    {slot, {{slot, 0, false, false, true, body.health, body.maxHealth}}});
            }
            else if (applied->effect == ReactionEffect::Heal)
            {
                body.health += applied->amount;
                beats.push_back({slot, {}, applied->amount, 0});
            }
            else if (applied->effect == ReactionEffect::Shield)
            {
                if (applied->source != applied->target)
                {
                    beats.push_back({actor(applied->source).slot, {}});
                }
                beats.push_back({slot, {}, 0, applied->amount});
            }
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
        beats.push_back({seat == 0 ? 0 : static_cast<int>(seat) + 2,
                         {},
                         body.health - initial.health,
                         body.shields - initial.shields});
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
    if (std::ranges::any_of(update.events,
                            [](const Event& event)
                            {
                                return std::holds_alternative<Refunded>(event);
                            }))
    {
        result = "目标失效，已返还卡牌和消耗的能量";
    }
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
        result += "  恢复 " + std::to_string(healed) + " 点生命值";
    }
    if (drawn)
    {
        result += "  抽牌 " + std::to_string(drawn);
    }
    return result;
}
} // namespace
bool Game::submit(const Command& command, std::size_t seat)
{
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

} // namespace milk::viewmodel

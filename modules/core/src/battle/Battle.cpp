#include "milk/core/Battle.hpp"

#include "battle/Actions.hpp"
#include "battle/Resolution.hpp"
#include "effect/Fighter.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"
#include "rules/Validation.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <limits>
#include <utility>
#include <variant>

namespace milk::battle
{
EnemyIntent intent(const BattleState& state, const Enemy& enemy)
{
    if (enemy.species == Species::Moth)
    {
        // 创建与恢复都检查双倍攻击不会溢出。独立的预览也可安全处理无效输入。
        const auto amount = std::clamp(enemy.attack, 0, std::numeric_limits<int>::max() / 2) * 2;
        return {state.turn % 2 == 1 ? EnemyMove::Charge : EnemyMove::Heavy, amount};
    }
    if (enemy.species == Species::Lantern && state.turn % 2 == 1)
    {
        for (const auto& ally : state.enemies)
        {
            if (ally.id != enemy.id && ally.body.health > 0)
            {
                return {EnemyMove::ShieldAlly, 1, ally.id};
            }
        }
    }
    return {EnemyMove::Attack, enemy.attack};
}

namespace
{
enum class Signal
{
    Lock,
    Open,
    Wait,
    Pass,
    Complete
};

struct Transition
{
    Phase from;
    Signal signal;
    Phase to;
};

// 未登记的转换一律拒绝。计时器只交付到期事实，内核不读取系统时钟。
constexpr std::array kTransitions{Transition{Phase::Choosing, Signal::Lock, Phase::Resolving},
                                  Transition{Phase::Choosing, Signal::Wait, Phase::Grace},
                                  Transition{Phase::Choosing, Signal::Pass, Phase::EnemyTurn},
                                  Transition{Phase::Resolving, Signal::Open, Phase::Choosing},
                                  Transition{Phase::Resolving, Signal::Wait, Phase::Grace},
                                  Transition{Phase::Resolving, Signal::Pass, Phase::EnemyTurn},
                                  Transition{Phase::Resolving, Signal::Complete, Phase::Finished},
                                  Transition{Phase::Grace, Signal::Open, Phase::Choosing},
                                  Transition{Phase::Grace, Signal::Pass, Phase::EnemyTurn},
                                  Transition{Phase::EnemyTurn, Signal::Open, Phase::Choosing},
                                  Transition{Phase::EnemyTurn, Signal::Complete, Phase::Finished}};

consteval bool isDeterministic()
{
    for (const auto& entry : kTransitions)
    {
        if (std::ranges::count_if(kTransitions,
                                  [&](const Transition& other)
                                  {
                                      return other.from == entry.from &&
                                             other.signal == entry.signal;
                                  }) != 1)
        {
            return false;
        }
    }
    return true;
}
static_assert(isDeterministic());

Error transition(BattleState& state, Signal signal, Catalog cards)
{
    for (const auto& entry : kTransitions)
    {
        if (entry.from == state.phase && entry.signal == signal)
        {
            if (state.window == std::numeric_limits<std::uint64_t>::max())
            {
                return Error::Overflow;
            }
            // 等缓冲真正结束再弃手牌，撤销结束不会触碰牌序。
            if (entry.to == Phase::EnemyTurn)
            {
                for (auto& actor : state.characters)
                {
                    if (actor.handSize > 0)
                    {
                        // 药水、技能和主动遗物不占抽牌配额，也不随手牌洗回牌库。
                        std::erase_if(actor.hand,
                                      [&](const auto& item)
                                      {
                                          if (definitionFor(cards, item.definition).kind !=
                                              ActionKind::Card)
                                          {
                                              return false;
                                          }
                                          actor.discard.push_back(item);
                                          return true;
                                      });
                    }
                }
            }
            state.phase = entry.to;
            ++state.window;
            return Error::None;
        }
    }
    return Error::WrongPhase;
}

bool anyoneCanAct(const BattleState& state, Catalog cards)
{
    return std::ranges::any_of(state.characters,
                               [&](const Character& actor)
                               {
                                   return hasLegalPlay(state, actor, cards);
                               });
}

Signal endSignal(const BattleState& state)
{
    const bool allExhausted = std::ranges::all_of(state.characters,
                                                  [](const Character& actor)
                                                  {
                                                      return actor.body.health == 0 ||
                                                             (actor.energy == 0 && !actor.hasEnded);
                                                  });
    return allExhausted ? Signal::Pass : Signal::Wait;
}

Error finishRound(BattleState& state, Catalog cards)
{
    if (state.outcome != Outcome::Ongoing)
    {
        return transition(state, Signal::Complete, cards);
    }
    for (auto& actor : state.characters)
    {
        actor.hasSkipped = false;
    }
    if (!anyoneCanAct(state, cards))
    {
        return transition(state, endSignal(state), cards);
    }
    ++state.round;
    return transition(state, Signal::Open, cards);
}

Error advanceEnemy(Resolution& context, Catalog cards)
{
    auto& state = context.state;
    for (const auto& enemy : state.enemies)
    {
        if (!enemy.body.health)
        {
            continue;
        }
        const auto plan = intent(state, enemy);
        if (plan.move == EnemyMove::Charge || !plan.amount)
        {
            continue;
        }
        if (plan.move == EnemyMove::ShieldAlly)
        {
            if (!context.remaining)
            {
                return Error::BudgetExceeded;
            }
            --context.remaining;
            auto& ally = *std::ranges::find(state.enemies, *plan.ally, &Enemy::id);
            if (const auto result = applyShield(ally.body, Shield{plan.amount});
                result != Error::None)
            {
                return result;
            }
            context.events.emplace_back(
                ReactionApplied{enemy.id, ally.id, ReactionEffect::Shield, plan.amount});
            continue;
        }
        const auto target = std::ranges::find_if(state.characters,
                                                 [](const Character& actor)
                                                 {
                                                     return actor.body.health > 0;
                                                 });
        if (target == state.characters.end())
        {
            return Error::InvalidTarget;
        }
        const Error error = resolveEnemyAttack(context, enemy.id, target->id, plan.amount);
        if (error != Error::None)
        {
            return error;
        }
        if (state.outcome != Outcome::Ongoing)
        {
            return transition(state, Signal::Complete, cards);
        }
    }
    ++state.turn;
    state.round = 1;
    state.firstSeat = (state.firstSeat + 1) % state.characters.size();
    for (auto& actor : state.characters)
    {
        actor.hasEnded = false;
        actor.hasSkipped = false;
        if (actor.body.health > 0)
        {
            actor.energy = actor.energyPerTurn;
            drawCards(actor, actor.handSize > 0 ? actor.handSize : 1);
        }
    }
    if (auto error = transition(state, Signal::Open, cards); error != Error::None)
    {
        return error;
    }
    return anyoneCanAct(state, cards) ? Error::None : transition(state, endSignal(state), cards);
}

Error markChoice(BattleState& state, const Command& command)
{
    const auto* skip = std::get_if<Skip>(&command);
    const auto* end = std::get_if<EndTurn>(&command);
    const auto* undo = std::get_if<UndoEnd>(&command);
    if (!skip && !end && !undo)
    {
        return Error::WrongPhase;
    }
    const CharacterId id = skip ? skip->source : (end ? end->source : undo->source);
    auto actor = std::ranges::find(state.characters, id, &Character::id);
    if (actor == state.characters.end())
    {
        return Error::UnknownCharacter;
    }
    if (actor->body.health == 0 || (skip && !isFreeToChoose(state, *actor)) ||
        (end && actor->hasEnded) || (undo && !actor->hasEnded))
    {
        return Error::NotAvailable;
    }
    if (skip)
    {
        actor->hasSkipped = true;
    }
    else
    {
        // 主动结束与已登记的攻击相互独立。撤销只清标记，不释放登记位。
        actor->hasEnded = end != nullptr;
    }
    return Error::None;
}

Error handleGrace(BattleState& state, Catalog cards, const Command& command)
{
    if (const auto* expire = std::get_if<Expire>(&command))
    {
        if (expire->window != state.window)
        {
            return Error::StaleWindow;
        }
        return transition(state, anyoneCanAct(state, cards) ? Signal::Open : Signal::Pass, cards);
    }
    if (!std::holds_alternative<UndoEnd>(command))
    {
        return Error::WrongPhase;
    }
    if (const auto error = markChoice(state, command); error != Error::None)
    {
        return error;
    }
    if (anyoneCanAct(state, cards))
    {
        ++state.round;
        return transition(state, Signal::Open, cards);
    }
    return endSignal(state) == Signal::Pass ? transition(state, Signal::Pass, cards) : Error::None;
}

void diagnose(Update& update, Resolution& context, Error error)
{
    update.error = error;
    update.failedAction = context.failedAction;
    update.failedStep = context.failedStep;
    update.failureChain = std::move(context.failureChain);
}

Error dispatch(Resolution& context, Catalog cards, const Command& command)
{
    auto& state = context.state;
    if (state.phase == Phase::Grace)
    {
        return handleGrace(state, cards, command);
    }
    if (state.phase == Phase::EnemyTurn && std::holds_alternative<AdvanceEnemy>(command))
    {
        const auto budget = std::get<AdvanceEnemy>(command).budget;
        if (budget != 0)
        {
            context.remaining = budget;
        }
        return advanceEnemy(context, cards);
    }
    if (state.phase != Phase::Choosing)
    {
        return Error::WrongPhase;
    }
    const auto* play = std::get_if<Play>(&command);
    const Error error = play ? playCard(context, cards, *play) : markChoice(state, command);
    if (error != Error::None || anyoneCanAct(state, cards))
    {
        return error;
    }
    return transition(state, Signal::Lock, cards);
}
} // namespace

Battle::Battle(BattleSetup setup)
    : mCards(std::move(setup.cards)),
      mState{std::move(setup.characters), std::move(setup.enemies), {}, setup.firstSeat},
      mBudget(setup.budget)
{
    mState.targetState = setup.targetState;
}

std::variant<Battle, Error> Battle::create(BattleSetup setup)
{
    if (const auto error = validateSetup(setup); error != Error::None)
    {
        return error;
    }
    for (auto& actor : setup.characters)
    {
        // 所有主动操作共享实例 ID、费用及合法目标校验。能力不依赖随机抽到。
        std::erase_if(actor.drawPile,
                      [&](const auto& item)
                      {
                          if (definitionFor(setup.cards, item.definition).kind == ActionKind::Card)
                          {
                              return false;
                          }
                          actor.hand.push_back(item);
                          return true;
                      });
        if (actor.handSize > 0)
        {
            random::shuffle(actor.drawPile, actor.shuffleState);
            drawCards(actor, actor.handSize);
        }
    }
    Battle battle(std::move(setup));
    if (!anyoneCanAct(battle.mState, battle.mCards))
    {
        if (auto error = transition(battle.mState, endSignal(battle.mState), battle.mCards);
            error != Error::None)
        {
            return error;
        }
    }
    return battle;
}

const BattleState& Battle::state() const
{
    return mState;
}

bool Battle::canAct(CharacterId source) const
{
    const auto actor = std::ranges::find(mState.characters, source, &Character::id);
    return mState.phase == Phase::Choosing && actor != mState.characters.end() &&
           hasLegalPlay(mState, *actor, mCards);
}

Update Battle::submit(const Command& command)
{
    Update update;
    if (const auto* retry = std::get_if<RetryResolution>(&command))
    {
        if (mState.phase != Phase::Resolving)
        {
            return {Error::WrongPhase};
        }
        resolve(update, retry->budget == 0 ? mBudget : retry->budget);
        update.accepted = update.error == Error::None;
        return update;
    }
    BattleState candidate = mState;
    Resolution context{candidate, update.events, mBudget};
    if (const Error error = dispatch(context, mCards, command); error != Error::None)
    {
        update.events.clear();
        diagnose(update, context, error);
        return update;
    }
    // 即使最后一个角色刚刚就绪，也先提交即时段，随后独立推进整轮。
    mState = std::move(candidate);
    update.accepted = true;
    if (mState.phase == Phase::Resolving)
    {
        resolve(update, mBudget);
    }
    return update;
}

void Battle::resolve(Update& update, std::size_t budget)
{
    BattleState candidate = mState;
    Events events;
    Resolution context{candidate, events, budget};
    update.error = resolveQueue(context, mCards);
    if (update.error != Error::None)
    {
        diagnose(update, context, update.error);
        return;
    }
    update.error = finishRound(candidate, mCards);
    if (update.error == Error::None)
    {
        update.events.insert(update.events.end(),
                             std::make_move_iterator(events.begin()),
                             std::make_move_iterator(events.end()));
        mState = std::move(candidate);
    }
}
} // namespace milk::battle

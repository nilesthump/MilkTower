#include "milk/application/Run.hpp"

#include "Decision.hpp"
#include "Stage.hpp"

#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::application
{
bool Run::validLoadouts(const RunSetup& setup)
{
    if (setup.loadouts.empty())
    {
        return true;
    }
    if (setup.loadouts.size() < setup.mode.avatarCount)
    {
        return false;
    }
    std::set<battle::DefinitionId> known;
    std::set<battle::DefinitionId> eligible;
    for (const auto& card : setup.cards)
    {
        known.insert(card.id);
        if (card.kind == battle::ActionKind::Card)
        {
            eligible.insert(card.id);
        }
    }
    const auto validDeck = [&](const auto& deck)
    {
        return !deck.empty() && std::ranges::all_of(deck,
                                                    [&](auto id)
                                                    {
                                                        return known.contains(id);
                                                    });
    };
    for (const auto& kit : setup.loadouts)
    {
        std::set<battle::DefinitionId> seen;
        if (kit.name.empty() || kit.style.empty() || !validDeck(kit.deck) || kit.rewards.empty())
        {
            return false;
        }
        for (const auto id : kit.rewards)
        {
            if (!eligible.contains(id) || !seen.insert(id).second)
            {
                return false;
            }
        }
    }
    return validDeck(setup.deck);
}

namespace
{
std::vector<battle::DefinitionId> rewardPool(const RunSetup& setup, std::size_t seat)
{
    if (!setup.loadouts.empty())
    {
        return selectedLoadout(setup, seat)->rewards;
    }
    std::vector<battle::DefinitionId> pool;
    for (const auto& card : setup.cards)
    {
        if (card.kind == battle::ActionKind::Card)
        {
            pool.push_back(card.id);
        }
    }
    return pool;
}

battle::Update submitRound(battle::Battle& fight, const battle::Command& command)
{
    auto update = fight.submit(command);
    if (update.error != battle::Error::BudgetExceeded)
    {
        return update;
    }
    // 重试上限只由本地驱动指定。再次失败保留诊断和已提交的即时段，禁止循环。
    constexpr std::size_t kRetryBudget = 8192;
    if (const auto* enemy = std::get_if<battle::AdvanceEnemy>(&command); enemy && !enemy->budget)
    {
        return fight.submit(battle::AdvanceEnemy{kRetryBudget});
    }
    if (!update.accepted || fight.state().phase != battle::Phase::Resolving)
    {
        return update;
    }
    auto retry = fight.submit(battle::RetryResolution{kRetryBudget});
    auto& events = update.events;
    events.insert(events.end(),
                  std::make_move_iterator(retry.events.begin()),
                  std::make_move_iterator(retry.events.end()));
    retry.events = std::move(events);
    retry.accepted = true;
    return retry;
}
} // namespace

void Run::addCard(std::size_t seat, battle::DefinitionId definition)
{
    // 按战位交错分配实例编号，独立选择的到达次序不影响发牌。
    auto& deck = mStates[seat].deck;
    const auto id = static_cast<std::uint32_t>(
        (deck.size() + mStates[seat].inventory.removed.size()) * seats() + seat + 1);
    deck.push_back({battle::CardId{id}, definition});
}

Run Run::unstarted()
{
    RunSetup empty;
    empty.avatars = {0};
    empty.controllers = {0};
    return Run(std::move(empty));
}

Run::Run(RunSetup setup)
    : mSetup(std::move(setup)),
      mStates(mSetup.seats),
      mTeamGold(mSetup.mode.teamGold)
{
    for (std::size_t seat = 0; seat < mSetup.seats; ++seat)
    {
        auto& player = mStates[seat];
        player.maxHealth = mSetup.maxHealth;
        player.health = mSetup.maxHealth;
        player.gold = mSetup.economy.enabled ? 0 : mSetup.mode.startingGold;
        player.choices = mSetup.entries;
        const auto& deck =
            mSetup.loadouts.empty() ? mSetup.deck : selectedLoadout(mSetup, seat)->deck;
        for (const auto definition : deck)
        {
            addCard(seat, definition);
        }
    }
    initEconomy();
}

std::variant<Run, battle::Error> Run::create(RunSetup setup, GenerationReport* report)
{
    GenerationReport generated;
    auto& result = report ? *report : generated;
    result = {setup.stage.chapter,
              setup.stage.templateId,
              setup.stage.algorithm,
              setup.seed,
              setup.seats};
    result.failure = "开局人数、角色属性或起始牌组无效";
    // 即使每位玩家每个节点都选一张奖励，新牌实例也不能越过标识符上限。
    constexpr std::size_t kMaxCards = std::numeric_limits<std::uint32_t>::max();
    auto maxDeck = setup.deck.size();
    for (const auto& kit : setup.loadouts)
    {
        maxDeck = std::max(maxDeck, kit.deck.size());
    }
    if (setup.maxHealth <= 0 || setup.energy <= 0 || setup.handSize <= 0 || setup.deck.empty() ||
        !decision::prepare(setup) || !validLoadouts(setup) || maxDeck > kMaxCards / setup.seats ||
        setup.nodes.size() > kMaxCards / setup.seats - maxDeck || !stage::generate(setup, result))
    {
        return battle::Error::InvalidSetup;
    }
    // 每个剧情阶段至多再发一张牌，分支不能绕过全局实例编号限制。
    auto remaining = kMaxCards / setup.seats - maxDeck - setup.nodes.size();
    for (const auto& node : setup.nodes)
    {
        if (node.branches.size() > remaining)
        {
            result.failure = "剧情发牌数量超出实例编号范围";
            return battle::Error::InvalidSetup;
        }
        remaining -= node.branches.size();
    }
    // 后续楼层也要能用当前规则与种子正常生成，避免在发完奖励后才发现断路。
    if (setup.world.floors > 1)
    {
        auto preview = setup;
        for (auto f = setup.floor + 1; f <= setup.world.floors; ++f)
        {
            preview.floor = f;
            GenerationReport trial;
            if (!stage::generate(preview, trial))
            {
                result = std::move(trial);
                return battle::Error::InvalidSetup;
            }
        }
    }
    Run run(std::move(setup));
    if (run.floor() > 1)
    {
        run.mCompleted = (run.floor() - 1) * run.mSetup.stage.floors.size();
    }
    for (const auto& node : run.nodes())
    {
        if (node.kind != NodeKind::Battle && node.kind != NodeKind::Boss)
        {
            continue;
        }
        // 校验所有候选，但不在开局预抽敌群，也不推进任何存档随机流。
        auto trial = node;
        const auto count = std::max<std::size_t>(1, node.encounters.size());
        for (std::size_t i = 0; i < count; ++i)
        {
            if (!node.encounters.empty())
            {
                trial.enemies = node.encounters[i].enemies;
            }
            auto created = run.makeBattle(trial);
            if (const auto* error = std::get_if<battle::Error>(&created))
            {
                result.failure = "卡牌或遭遇不符合战斗规则，节点 " + std::to_string(node.id.value);
                return *error;
            }
        }
    }
    run.mGeneration = result;
    return run;
}

std::variant<battle::Battle, battle::Error> Run::makeBattle(const Node& node) const
{
    std::vector<battle::Character> heroes;
    for (std::size_t seat = 0; seat < mSetup.seats; ++seat)
    {
        const auto& player = mStates[seat];
        battle::Character hero{battle::CharacterId{static_cast<std::uint32_t>(seat + 1)}};
        hero.body.health = player.health;
        hero.body.maxHealth = player.maxHealth;
        hero.body.shields = openingShields(seat);
        hero.attackBonus = attackBonus(seat);
        hero.energy = mSetup.energy + openingEnergy(seat);
        hero.energyPerTurn = mSetup.energy;
        hero.drawPile = player.deck;
        hero.handSize = mSetup.handSize;
        hero.shuffleState = stage::deckSeed(node, seat);
        heroes.push_back(std::move(hero));
    }
    battle::BattleSetup setup{mSetup.cards, std::move(heroes), node.enemies};
    setup.targetState = stage::targetSeed(node);
    return battle::Battle::create(std::move(setup));
}

bool Run::enter(NodeId id)
{
    if (mSetup.mode.route.method != VoteMethod::Host && seats() > 1)
    {
        return false;
    }
    return commitRoute(id);
}

bool Run::commitRoute(NodeId id)
{
    const auto& team = state();
    if (hasOverflow() || team.phase != RunPhase::Map ||
        std::ranges::find(team.choices, id) == team.choices.end())
    {
        return false;
    }
    auto slot = std::ranges::find(mSetup.nodes, id, &Node::id);
    if (slot == mSetup.nodes.end())
    {
        return false;
    }
    auto node = *slot;
    if (!stage::reveal(node, mStates, controllers(), mSetup))
    {
        return false;
    }
    const bool instant = node.kind == NodeKind::Rest || node.kind == NodeKind::Treasure;
    if (node.kind == NodeKind::Treasure)
    {
        grantTreasure(node);
    }
    else if (node.kind == NodeKind::Rest)
    {
        for (auto& player : mStates)
        {
            player.health += std::min(node.heal, player.maxHealth - player.health);
        }
    }
    else if (node.kind == NodeKind::Shop || node.kind == NodeKind::Story)
    {
        for (auto& player : mStates)
        {
            player.phase = node.kind == NodeKind::Shop ? RunPhase::Shop : RunPhase::Story;
            player.choices.clear();
        }
    }
    else
    {
        auto created = makeBattle(node);
        auto* battle = std::get_if<battle::Battle>(&created);
        if (!battle)
        {
            return false;
        }
        mBattle = std::move(*battle);
        for (auto& player : mStates)
        {
            player.phase = RunPhase::Battle;
            player.choices.clear();
        }
    }
    *slot = std::move(node);
    mConflict = false;
    for (auto& player : mStates)
    {
        player.path.push_back(id);
        player.routeVote.reset();
    }
    if (instant)
    {
        returnToMap(*slot);
    }
    return true;
}

battle::Update Run::submit(const battle::Command& command)
{
    if (state().phase != RunPhase::Battle)
    {
        return {battle::Error::WrongPhase};
    }
    auto update = submitRound(*mBattle, command);
    const auto& battleState = mBattle->state();
    for (std::size_t seat = 0; seat < mSetup.seats; ++seat)
    {
        mStates[seat].health = battleState.characters[seat].body.health;
    }
    if (battleState.outcome == battle::Outcome::Ongoing)
    {
        return update;
    }
    const auto id = state().path.back();
    const bool won = battleState.outcome == battle::Outcome::Victory;
    const bool boss = findNode(id)->kind == NodeKind::Boss;
    if (won && (!boss || floor() < world().floors))
    {
        victoryIncome(boss);
        offerRewards(id);
    }
    else
    {
        for (auto& player : mStates)
        {
            player.phase = won ? RunPhase::Victory : RunPhase::Defeat;
        }
    }
    return update;
}

void Run::offerRewards(NodeId id)
{
    const auto& node = *findNode(id);
    const auto count = stage::scaling(mSetup, node).rewardCount;
    for (std::size_t seat = 0; seat < mSetup.seats; ++seat)
    {
        auto& player = mStates[seat];
        player.rewards = rewardPool(mSetup, seat);
        std::ranges::sort(player.rewards);
        player.rewardState = stage::rewardSeed(node, seat);
        random::shuffle(player.rewards, player.rewardState);
        player.rewards.resize(std::min(count, player.rewards.size()));
        player.phase = RunPhase::Reward;
    }
}

bool Run::reward(std::optional<battle::DefinitionId> choice)
{
    return reward(0, choice);
}

bool Run::rewarded(std::size_t seat) const
{
    return seat < mSetup.seats && mStates[seat].rewardConfirmed;
}

bool Run::reward(std::size_t seat, std::optional<battle::DefinitionId> choice)
{
    if (seat >= mSetup.seats || state().phase != RunPhase::Reward || rewarded(seat))
    {
        return false;
    }
    const auto& candidates = mStates[seat].rewards;
    if (choice && std::ranges::find(candidates, *choice) == candidates.end())
    {
        return false;
    }
    mStates[seat].rewardConfirmed = true;
    mStates[seat].rewardChoice = choice;
    if (!std::ranges::all_of(mStates, &RunState::rewardConfirmed))
    {
        return true;
    }
    for (std::size_t index = 0; index < mSetup.seats; ++index)
    {
        auto& player = mStates[index];
        if (const auto& card = player.rewardChoice)
        {
            addCard(index, *card);
        }
        // 全队胜利后，倒下的角色以一点生命进入后续节点。
        player.health = std::max(1, player.health);
    }
    const auto& node = *findNode(state().path.back());
    if (node.kind == NodeKind::Boss && floor() < world().floors)
    {
        grantTreasure(node);
    }
    returnToMap(node);
    return true;
}

void Run::returnToMap(const Node& node)
{
    mConflict = false;
    ++mCompleted;
    const bool advance = node.next.empty() && floor() < world().floors;
    auto next = advance ? mSetup.entries : node.next;
    if (advance)
    {
        // 切换模板会使原节点引用失效。所有层已在建局时用相同输入预检。
        ++mSetup.floor;
        if (!stage::generate(mSetup, mGeneration))
        {
            throw std::logic_error("已验证的楼层无法重建");
        }
    }
    for (auto& player : mStates)
    {
        if (advance)
        {
            player.path.clear();
        }
        player.choices = next;
        player.phase = RunPhase::Map;
        player.rewards.clear();
        player.rewardConfirmed = false;
        player.rewardChoice.reset();
        player.option.reset();
        player.confirmed = false;
    }
    mBattle.reset();
}

const WorldRules& Run::world() const
{
    return mSetup.world;
}

std::uint32_t Run::floor() const
{
    return mSetup.floor;
}

std::uint64_t Run::completed() const
{
    return mCompleted;
}

std::size_t Run::seats() const
{
    return mStates.size();
}

const GenerationReport& Run::generation() const
{
    return mGeneration;
}

const RunState& Run::state() const
{
    return mStates.front();
}

const RunState& Run::state(std::size_t seat) const
{
    return mStates.at(seat);
}

const std::vector<Node>& Run::nodes() const
{
    return mSetup.nodes;
}

const Node* Run::findNode(NodeId id) const
{
    const auto node = std::ranges::find(mSetup.nodes, id, &Node::id);
    return node == mSetup.nodes.end() ? nullptr : &*node;
}

const battle::BattleState* Run::battleState() const
{
    return mBattle ? &mBattle->state() : nullptr;
}
} // namespace milk::application

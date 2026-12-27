#include "milk/application/Run.hpp"

#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
constexpr std::size_t kRewardCount = 3;
constexpr std::uint64_t kDeckStream = 0;
constexpr std::uint64_t kRewardStream = 1;

std::uint64_t nodeSeed(std::uint64_t seed, NodeId id, std::uint64_t stream, std::size_t seat)
{
    // 位 0 区分用途，位 1 到 32 为节点，高位为战位。保留单人原有随机序列。
    seed ^=
        (static_cast<std::uint64_t>(seat) << 33) | (static_cast<std::uint64_t>(id) << 1) | stream;
    return random::next(seed);
}

void addCard(std::vector<battle::BattleCard>& deck,
             std::size_t seat,
             std::size_t seats,
             battle::DefinitionId definition)
{
    // 双人按奇偶分配实例编号，独立选择的到达次序不影响发牌。
    const auto id = static_cast<std::uint32_t>(deck.size() * seats + seat + 1);
    deck.push_back({battle::CardId{id}, definition});
}

bool validNode(const Node& node)
{
    switch (node.kind)
    {
        case NodeKind::Rest:
            return !node.next.empty() && node.enemies.empty() && node.heal > 0;
        case NodeKind::Battle:
            return !node.next.empty() && !node.enemies.empty() && node.heal == 0;
        case NodeKind::Boss:
            return node.next.empty() && !node.enemies.empty() && node.heal == 0;
    }
    return false;
}

bool validMap(const RunSetup& setup)
{
    if (setup.entries.empty())
    {
        return false;
    }
    struct Vertex
    {
        const Node* node;
        std::size_t incoming = 0;
    };
    std::map<NodeId, Vertex> graph;
    for (const auto& node : setup.nodes)
    {
        if (!validNode(node) || !graph.emplace(node.id, Vertex{&node}).second)
        {
            return false;
        }
    }
    for (const auto& node : setup.nodes)
    {
        std::set<NodeId> links;
        for (NodeId next : node.next)
        {
            auto target = graph.find(next);
            if (target == graph.end() || !links.insert(next).second)
            {
                return false;
            }
            ++target->second.incoming;
        }
    }

    // 入口必须正好覆盖所有根节点。从入口做拓扑遍历同时检查孤岛、环和悬空节点。
    std::vector<NodeId> queue = setup.entries;
    std::set<NodeId> seen;
    for (const NodeId entry : queue)
    {
        auto vertex = graph.find(entry);
        if (vertex == graph.end() || vertex->second.incoming != 0 || !seen.insert(entry).second)
        {
            return false;
        }
    }
    for (std::size_t i = 0; i < queue.size(); ++i)
    {
        for (NodeId next : graph.at(queue[i]).node->next)
        {
            if (--graph.at(next).incoming == 0)
            {
                queue.push_back(next);
            }
        }
    }
    return queue.size() == graph.size();
}
} // namespace

Run::Run(RunSetup setup)
    : mSetup(std::move(setup)),
      mStates(mSetup.seats)
{
    for (std::size_t seat = 0; seat < mSetup.seats; ++seat)
    {
        auto& player = mStates[seat];
        player.maxHealth = mSetup.maxHealth;
        player.health = mSetup.maxHealth;
        player.choices = mSetup.entries;
        for (const auto definition : mSetup.deck)
        {
            addCard(player.deck, seat, mSetup.seats, definition);
        }
    }
}

std::variant<Run, battle::Error> Run::create(RunSetup setup)
{
    // 即使每位玩家每个节点都选一张奖励，新牌实例也不能越过标识符上限。
    constexpr std::size_t kMaxCards = std::numeric_limits<std::uint32_t>::max();
    if (setup.maxHealth <= 0 || setup.energy <= 0 || setup.handSize <= 0 || setup.deck.empty() ||
        setup.seats == 0 || setup.seats > 2 || setup.deck.size() > kMaxCards / setup.seats ||
        setup.nodes.size() > kMaxCards / setup.seats - setup.deck.size() || !validMap(setup))
    {
        return battle::Error::InvalidSetup;
    }
    const auto factor = static_cast<int>(setup.seats);
    for (auto& node : setup.nodes)
    {
        for (auto& enemy : node.enemies)
        {
            auto& body = enemy.body;
            if (body.health <= 0 || body.health > body.maxHealth ||
                body.reviveHealth > body.maxHealth ||
                body.maxHealth > std::numeric_limits<int>::max() / factor)
            {
                return battle::Error::InvalidSetup;
            }
            body.health *= factor;
            body.maxHealth *= factor;
        }
    }
    Run run(std::move(setup));
    for (const auto& node : run.nodes())
    {
        if (node.kind != NodeKind::Rest)
        {
            auto created = run.makeBattle(node);
            if (const auto* error = std::get_if<battle::Error>(&created))
            {
                return *error;
            }
        }
    }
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
        hero.energy = mSetup.energy;
        hero.energyPerTurn = mSetup.energy;
        hero.drawPile = player.deck;
        hero.handSize = mSetup.handSize;
        hero.shuffleState = nodeSeed(mSetup.seed, node.id, kDeckStream, seat);
        heroes.push_back(std::move(hero));
    }
    return battle::Battle::create({mSetup.cards, std::move(heroes), node.enemies});
}

bool Run::enter(NodeId id)
{
    const auto& team = state();
    if (team.phase != RunPhase::Map || std::ranges::find(team.choices, id) == team.choices.end())
    {
        return false;
    }
    const Node& node = *findNode(id);
    if (node.kind == NodeKind::Rest)
    {
        for (auto& player : mStates)
        {
            player.health += std::min(node.heal, player.maxHealth - player.health);
        }
        returnToMap(node);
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
    for (auto& player : mStates)
    {
        player.path.push_back(id);
    }
    return true;
}

battle::Update Run::submit(const battle::Command& command)
{
    if (state().phase != RunPhase::Battle)
    {
        return {battle::Error::WrongPhase};
    }
    auto update = mBattle->submit(command);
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
    if (won && findNode(id)->kind != NodeKind::Boss)
    {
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
    for (std::size_t seat = 0; seat < mSetup.seats; ++seat)
    {
        auto& player = mStates[seat];
        for (const auto& card : mSetup.cards)
        {
            player.rewards.push_back(card.id);
        }
        std::ranges::sort(player.rewards);
        auto seed = nodeSeed(mSetup.seed, id, kRewardStream, seat);
        random::shuffle(player.rewards, seed);
        player.rewards.resize(std::min(kRewardCount, player.rewards.size()));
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
            addCard(player.deck, index, mSetup.seats, *card);
        }
        // 全队胜利后，倒下的角色以一点生命进入后续节点。
        player.health = std::max(1, player.health);
    }
    returnToMap(*findNode(state().path.back()));
    return true;
}

void Run::returnToMap(const Node& node)
{
    for (auto& player : mStates)
    {
        player.choices = node.next;
        player.phase = RunPhase::Map;
        player.rewards.clear();
        player.rewardConfirmed = false;
        player.rewardChoice.reset();
    }
    mBattle.reset();
}

std::size_t Run::seats() const
{
    return mStates.size();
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

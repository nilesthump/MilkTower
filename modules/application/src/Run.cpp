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

std::uint64_t nodeSeed(std::uint64_t seed, NodeId id, std::uint64_t stream)
{
    // 每个节点分配独立的洗牌和奖励子流。来回查看同一个选择界面不会重新采样。
    seed ^= (static_cast<std::uint64_t>(id) << 1) | stream;
    return random::next(seed);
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
    : mSetup(std::move(setup))
{
    mState.maxHealth = mSetup.maxHealth;
    mState.health = mSetup.maxHealth;
    mState.choices = mSetup.entries;
    std::uint32_t nextId = 1;
    for (const auto definition : mSetup.deck)
    {
        mState.deck.push_back({battle::CardId{nextId++}, definition});
    }
}

std::variant<Run, battle::Error> Run::create(RunSetup setup)
{
    // 即使每个节点都选一张奖励，新牌实例也不能越过标识符上限。
    constexpr std::size_t kMaxCards = std::numeric_limits<std::uint32_t>::max();
    if (setup.maxHealth <= 0 || setup.energy <= 0 || setup.handSize <= 0 || setup.deck.empty() ||
        setup.deck.size() > kMaxCards || setup.nodes.size() > kMaxCards - setup.deck.size() ||
        !validMap(setup))
    {
        return battle::Error::InvalidSetup;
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
    battle::Character hero{battle::CharacterId{1}};
    hero.body.health = mState.health;
    hero.body.maxHealth = mState.maxHealth;
    hero.energy = mSetup.energy;
    hero.energyPerTurn = mSetup.energy;
    hero.drawPile = mState.deck;
    hero.handSize = mSetup.handSize;
    hero.shuffleState = nodeSeed(mSetup.seed, node.id, kDeckStream);
    return battle::Battle::create({mSetup.cards, {hero}, node.enemies});
}

bool Run::enter(NodeId id)
{
    if (mState.phase != RunPhase::Map ||
        std::ranges::find(mState.choices, id) == mState.choices.end())
    {
        return false;
    }
    const Node& node = *findNode(id);
    if (node.kind == NodeKind::Rest)
    {
        mState.health += std::min(node.heal, mState.maxHealth - mState.health);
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
        mState.phase = RunPhase::Battle;
        mState.choices.clear();
    }
    mState.path.push_back(id);
    return true;
}

battle::Update Run::submit(const battle::Command& command)
{
    if (mState.phase != RunPhase::Battle)
    {
        return {battle::Error::WrongPhase};
    }
    auto update = mBattle->submit(command);
    const auto& state = mBattle->state();
    mState.health = state.characters.front().body.health;
    if (state.outcome == battle::Outcome::Defeat)
    {
        mState.phase = RunPhase::Defeat;
    }
    else if (state.outcome == battle::Outcome::Victory)
    {
        const Node& node = *findNode(mState.path.back());
        if (node.kind == NodeKind::Boss)
        {
            mState.phase = RunPhase::Victory;
        }
        else
        {
            offerRewards(node.id);
        }
    }
    return update;
}

void Run::offerRewards(NodeId id)
{
    for (const auto& card : mSetup.cards)
    {
        mState.rewards.push_back(card.id);
    }
    std::ranges::sort(mState.rewards);
    auto seed = nodeSeed(mSetup.seed, id, kRewardStream);
    random::shuffle(mState.rewards, seed);
    mState.rewards.resize(std::min(kRewardCount, mState.rewards.size()));
    mState.phase = RunPhase::Reward;
}

bool Run::reward(std::optional<battle::DefinitionId> choice)
{
    if (mState.phase != RunPhase::Reward)
    {
        return false;
    }
    if (choice)
    {
        if (std::ranges::find(mState.rewards, *choice) == mState.rewards.end())
        {
            return false;
        }
        const auto nextId = static_cast<std::uint32_t>(mState.deck.size() + 1);
        mState.deck.push_back({battle::CardId{nextId}, *choice});
    }
    // 若敌人先全灭，随后亡语击倒英雄，按死亡队列获胜的英雄保留一点生命继续。
    mState.health = std::max(1, mState.health);
    returnToMap(*findNode(mState.path.back()));
    return true;
}

void Run::returnToMap(const Node& node)
{
    mState.choices = node.next;
    mState.phase = RunPhase::Map;
    mState.rewards.clear();
    mBattle.reset();
}

const RunState& Run::state() const
{
    return mState;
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

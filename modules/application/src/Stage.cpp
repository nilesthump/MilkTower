#include "Stage.hpp"

#include "milk/application/World.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace milk::application::stage
{
namespace
{
using Index = std::map<NodeId, std::size_t>;

// 算法 v1 固定派生顺序和用途编号。章节尝试次数不会改变同一节点的洗牌、遭遇或奖励。
enum class Stream : std::uint64_t
{
    Chapter = 1,
    Template,
    Version,
    Layout,
    Node,
    Encounter,
    Deck,
    Reward,
    Refresh,
    Target,
    Floor,
    Exit
};

std::uint64_t derive(std::uint64_t root, Stream stream, std::uint64_t key)
{
    root ^= static_cast<std::uint64_t>(stream);
    auto state = random::next(root) ^ key;
    return random::next(state);
}

bool validScale(const ScalePolicy& policy)
{
    std::size_t last = 0;
    for (const auto& rule : policy)
    {
        if (rule.characters <= last || rule.healthPercent <= 0 || rule.attackPercent < 0 ||
            rule.rewardCount == 0 || rule.rewardCount > 3)
        {
            return false;
        }
        last = rule.characters;
    }
    return policy.empty() || policy.front().characters == 1;
}

bool validWorld(const RunSetup& setup)
{
    const auto& world = setup.world;
    const auto validFloors = [&](const auto& list)
    {
        return std::ranges::is_sorted(list) && std::ranges::adjacent_find(list) == list.end() &&
               (list.empty() || (list.front() && list.back() <= world.floors));
    };
    const auto validRoster = [&](const auto& types)
    {
        return types.empty() || (types.size() == world.floors &&
                                 std::ranges::all_of(types,
                                                     [](battle::Species type)
                                                     {
                                                         return type >= battle::Species::Mushroom &&
                                                                type <= battle::Species::Lantern &&
                                                                type != battle::Species::King;
                                                     }));
    };
    return world.floors >= 1 && world.floors <= 64 && setup.floor && setup.floor <= world.floors &&
           validFloors(world.bossFloors) && !world.bossFloors.empty() &&
           world.bossFloors.back() == world.floors && validFloors(world.wetlands) &&
           validRoster(world.mushrooms) && validRoster(world.bats) && world.rainHeal >= 0 &&
           world.rainSteps <= setup.stage.floors.size() && world.treasureWeight <= 10000 &&
           world.storyWeight <= 10000 && world.shopWeight <= 10000 &&
           (world.treasureWeight || world.storyWeight || world.shopWeight);
}

bool prepareEnemies(std::vector<battle::Enemy>& enemies,
                    const RunSetup& setup,
                    const Node& node,
                    bool rain)
{
    const auto rule = scaling(setup, node);
    const auto& world = setup.world;
    const bool boss = node.kind == NodeKind::Boss;
    const int healthGrowth = boss ? world.bossHealthGrowth : world.healthGrowth;
    const int attackGrowth = boss ? world.bossAttackGrowth : world.attackGrowth;
    std::set<battle::EnemyId> ids;
    for (auto& enemy : enemies)
    {
        auto& body = enemy.body;
        if (!ids.insert(enemy.id).second || body.health <= 0 || body.health > body.maxHealth ||
            body.reviveHealth > body.maxHealth || body.defense < 0 || body.block < 0 ||
            body.shields < 0 || body.counterDamage < 0 || body.deathDamage < 0)
        {
            return false;
        }
        // 楼层替换按种类而非战位进行。首领、手工指定的稀有怪物保留自己的种类。
        if (!boss && enemy.species == battle::Species::Mushroom && !world.mushrooms.empty())
        {
            enemy.species = world.mushrooms[setup.floor - 1];
        }
        else if (!boss && enemy.species == battle::Species::Bat && !world.bats.empty())
        {
            enemy.species = world.bats[setup.floor - 1];
        }
        if (enemy.species == battle::Species::Beetle && body.reactions.empty())
        {
            body.reactions.push_back({battle::ReactionKind::Counter,
                                      2,
                                      1,
                                      1,
                                      0,
                                      battle::Condition::Damaged,
                                      battle::ReactionEffect::Damage});
        }
        const auto health = [&](int base)
        {
            return scaledStat(base, healthGrowth, setup.floor, rule.healthPercent);
        };
        body.health = health(body.health);
        body.maxHealth = health(body.maxHealth);
        body.reviveHealth = health(body.reviveHealth);
        enemy.attack = scaledStat(enemy.attack, attackGrowth, setup.floor, rule.attackPercent);
        if (body.health <= 0 || body.maxHealth <= 0 || body.reviveHealth < 0 || enemy.attack < 0 ||
            (enemy.species == battle::Species::Moth &&
             enemy.attack > std::numeric_limits<int>::max() / 2))
        {
            return false;
        }
        if (rain && !battle::isFlying(enemy.species))
        {
            if (body.shields == std::numeric_limits<int>::max())
            {
                return false;
            }
            ++body.shields;
            enemy.rainShield = true;
        }
    }
    if (rule.enemyLimit > 0 && enemies.size() > rule.enemyLimit)
    {
        enemies.resize(rule.enemyLimit);
    }
    return !enemies.empty();
}

bool prepareNode(const RunSetup& setup, Node& node)
{
    if (!validScale(node.scale) || node.revealed || node.encounterId != 0 || node.seed != 0 ||
        node.encounterState != 0)
    {
        return false;
    }
    if (node.kind == NodeKind::Shop || node.kind == NodeKind::Story)
    {
        return !node.next.empty() && node.enemies.empty() && node.encounters.empty() &&
               node.heal == 0;
    }
    if (node.kind == NodeKind::Rest)
    {
        return !node.next.empty() && node.enemies.empty() && node.encounters.empty() &&
               node.heal > 0;
    }
    if ((node.kind != NodeKind::Battle && node.kind != NodeKind::Boss) ||
        (node.kind == NodeKind::Boss) != node.next.empty() || node.heal != 0)
    {
        return false;
    }
    const auto check = [&](std::vector<battle::Enemy>& enemies)
    {
        if (setup.world.floors == 1)
        {
            return prepareEnemies(enemies, setup, node, false);
        }
        // 多层模板只对副本预检数值边界，实际敌群在首次揭示时按当前天气生成。
        auto trial = enemies;
        return prepareEnemies(trial, setup, node, rainRemaining(setup.world, setup.floor, 0) > 0);
    };
    if (node.encounters.empty())
    {
        return check(node.enemies);
    }
    std::ranges::sort(node.encounters, {}, &Encounter::id);
    bool hasFallback = false;
    std::uint32_t previous = 0;
    for (auto& encounter : node.encounters)
    {
        if (encounter.id <= previous || encounter.minCharacters == 0 ||
            encounter.maxHealthPercent < 1 || encounter.maxHealthPercent > 100 ||
            !check(encounter.enemies))
        {
            return false;
        }
        previous = encounter.id;
        hasFallback |= encounter.minCharacters <= setup.seats && encounter.maxHealthPercent == 100;
    }
    return node.enemies.empty() && hasFallback;
}

// 静态地图和生成地图共用拓扑校验。入口须恰好是所有根，并且每个节点都能抵达本层出口。
std::vector<std::size_t>
traversal(const std::vector<Node>& nodes, const std::vector<NodeId>& entries, const Index& index)
{
    std::vector<std::size_t> incoming(nodes.size());
    for (const auto& node : nodes)
    {
        std::set<NodeId> seen;
        for (NodeId id : node.next)
        {
            if (!index.contains(id) || !seen.insert(id).second)
            {
                return {};
            }
            ++incoming[index.at(id)];
        }
    }
    std::vector<std::size_t> queue;
    std::set<NodeId> roots;
    for (const auto id : entries)
    {
        if (!index.contains(id) || !roots.insert(id).second || incoming[index.at(id)] != 0)
        {
            return {};
        }
        queue.push_back(index.at(id));
    }
    for (std::size_t i = 0; i < queue.size(); ++i)
    {
        for (const auto id : nodes[queue[i]].next)
        {
            if (--incoming[index.at(id)] == 0)
            {
                queue.push_back(index.at(id));
            }
        }
    }
    if (queue.size() != nodes.size())
    {
        return {};
    }
    std::vector<bool> reachesExit(nodes.size());
    for (auto i = queue.rbegin(); i != queue.rend(); ++i)
    {
        const auto& node = nodes[*i];
        reachesExit[*i] =
            node.next.empty() || std::ranges::any_of(node.next,
                                                     [&](NodeId next)
                                                     {
                                                         return reachesExit[index.at(next)];
                                                     });
        if (!reachesExit[*i])
        {
            return {};
        }
    }
    return queue;
}

bool validLayers(const RunSetup& setup, const Index& index)
{
    const auto& stage = setup.stage;
    if (stage.floors.empty())
    {
        return stage.shuffleFloors.empty();
    }
    if (stage.floors.size() < 2 ||
        !std::ranges::is_permutation(stage.floors.front(), setup.entries))
    {
        return false;
    }
    std::set<NodeId> seen;
    std::set<std::size_t> shuffled;
    for (auto floor : stage.shuffleFloors)
    {
        if (floor == 0 || floor > stage.floors.size() || !shuffled.insert(floor).second)
        {
            return false;
        }
    }
    for (std::size_t i = 0; i < stage.floors.size(); ++i)
    {
        const auto& layer = stage.floors[i];
        if (layer.empty())
        {
            return false;
        }
        for (auto id : layer)
        {
            if (!index.contains(id) || !seen.insert(id).second)
            {
                return false;
            }
            const auto& node = setup.nodes[index.at(id)];
            if ((node.kind == NodeKind::Boss) != (i + 1 == stage.floors.size()))
            {
                return false;
            }
            for (auto next : node.next)
            {
                if (!std::ranges::binary_search(stage.floors[i + 1], next))
                {
                    return false;
                }
            }
        }
    }
    return seen.size() == setup.nodes.size();
}

// 每层先保留对应位置间的主路，再采样跨路。若模板的主路缺失，补上覆盖所需的候选边。
void layout(std::vector<Node>& nodes,
            const RunSetup& setup,
            const Index& index,
            std::uint64_t& state)
{
    const auto& stage = setup.stage;
    for (std::size_t i = 1; i < stage.floors.size(); ++i)
    {
        const auto& from = stage.floors[i - 1];
        const auto& to = stage.floors[i];
        std::set<NodeId> reached;
        for (std::size_t j = 0; j < from.size(); ++j)
        {
            auto& roads = nodes[index.at(from[j])].next;
            std::ranges::sort(roads);
            const auto main = to[j % to.size()];
            const auto required = std::ranges::binary_search(roads, main) ? main : roads.front();
            std::vector<NodeId> selected;
            for (auto target : roads)
            {
                if (target == required || (random::next(state) & 1U) != 0)
                {
                    selected.push_back(target);
                }
            }
            roads = std::move(selected);
            reached.insert(roads.begin(), roads.end());
        }
        for (auto id : to)
        {
            if (reached.contains(id))
            {
                continue;
            }
            for (auto source : from)
            {
                const auto& allowed = setup.nodes[index.at(source)].next;
                if (std::ranges::find(allowed, id) != allowed.end())
                {
                    auto& roads = nodes[index.at(source)].next;
                    roads.push_back(id);
                    std::ranges::sort(roads);
                    break;
                }
            }
        }
    }
    // 身份与边固定在槽位，地点类型、名称、遭遇池和规模覆盖一起移动。
    for (auto floor : stage.shuffleFloors)
    {
        const auto& slots = stage.floors[floor - 1];
        auto assignments = slots;
        random::shuffle(assignments, state);
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            auto& slot = nodes[index.at(slots[i])];
            auto roads = std::move(slot.next);
            slot = setup.nodes[index.at(assignments[i])];
            slot.id = slots[i];
            slot.next = std::move(roads);
        }
    }
}

// 任何替换都只修改内容，出口仍是模板末排唯一的无后继槽位。
bool configureFloor(RunSetup& setup, const Index& index, std::uint64_t exitSeed)
{
    const auto& rows = setup.stage.floors;
    const auto& world = setup.world;
    if (rows.size() < 3 || rows.back().size() != 1)
    {
        return false;
    }
    const auto& sources = setup.templateNodes;
    const auto shop = std::ranges::find(sources, NodeKind::Shop, &Node::kind);
    const auto story = std::ranges::find(sources, NodeKind::Story, &Node::kind);
    if (shop == sources.end() || (world.storyWeight && story == sources.end()))
    {
        return false;
    }
    auto& exit = setup.nodes[index.at(rows.back().front())];
    if (!std::ranges::binary_search(world.bossFloors, setup.floor))
    {
        const auto choice =
            random::index(world.treasureWeight + world.storyWeight + world.shopWeight, exitSeed);
        const auto slot = exit.id;
        if (choice < world.treasureWeight)
        {
            exit = {slot, "星露宝匣", NodeKind::Treasure, {}};
        }
        else
        {
            const bool isStory = choice < world.treasureWeight + world.storyWeight;
            exit = isStory ? *story : *shop;
            exit.name = isStory ? "层底许愿" : "层底集市";
            exit.id = slot;
            exit.next.clear();
        }
    }
    // 所有通向终局的路线在最后一战前都有消费机会，不依赖此前是否选择过商店。
    if (setup.floor == world.floors)
    {
        for (const auto slot : rows[rows.size() - 2])
        {
            auto& target = setup.nodes[index.at(slot)];
            auto roads = std::move(target.next);
            target = *shop;
            target.name = "塔顶补给站";
            target.id = slot;
            target.next = std::move(roads);
        }
    }
    return true;
}

bool satisfies(const std::vector<Node>& nodes,
               const std::vector<std::size_t>& order,
               const std::vector<NodeId>& entries,
               const Index& index,
               const PathRequirement& rule)
{
    // 反向动态规划。所有路径取最短计数，至少一条路径取最长计数，不能按全图总数判断。
    std::vector<std::size_t> counts(nodes.size());
    for (auto i = order.rbegin(); i != order.rend(); ++i)
    {
        const auto& node = nodes[*i];
        std::size_t suffix = 0;
        if (!node.next.empty())
        {
            suffix = counts[index.at(node.next.front())];
            for (auto next : node.next)
            {
                const auto count = counts[index.at(next)];
                suffix = rule.everyPath ? std::min(suffix, count) : std::max(suffix, count);
            }
        }
        counts[*i] = suffix + (node.kind == rule.kind ? 1U : 0U);
    }
    const auto satisfied = [&](NodeId entry)
    {
        return counts[index.at(entry)] >= rule.minimum;
    };
    return rule.everyPath ? std::ranges::all_of(entries, satisfied)
                          : std::ranges::any_of(entries, satisfied);
}
} // namespace

ScaleRule scaling(const RunSetup& setup, const Node& node)
{
    const auto& policy = node.scale.empty() ? setup.scale : node.scale;
    ScaleRule chosen{setup.seats, static_cast<int>(setup.seats) * 100};
    for (const auto& rule : policy)
    {
        if (rule.characters <= setup.seats)
        {
            chosen = rule;
        }
    }
    return chosen;
}

bool generate(RunSetup& setup, GenerationReport& report)
{
    auto& stage = setup.stage;
    report = {stage.chapter, stage.templateId, stage.algorithm, setup.seed, setup.seats};
    report.failure = "章节声明或规模策略无效";
    if (stage.algorithm != 1 || stage.chapter == 0 || stage.templateId == 0 ||
        stage.maxAttempts == 0 || stage.maxAttempts > 64 || !validScale(setup.scale))
    {
        return false;
    }
    if (!validWorld(setup))
    {
        report.failure = "楼层、首领、天气或怪物配置无效";
        return false;
    }
    if (setup.world.floors > 1)
    {
        if (setup.templateNodes.empty())
        {
            setup.templateNodes = setup.nodes;
        }
        else
        {
            setup.nodes = setup.templateNodes;
        }
    }
    std::ranges::sort(stage.shuffleFloors);
    for (auto& floor : stage.floors)
    {
        std::ranges::sort(floor);
    }
    Index index;
    for (std::size_t i = 0; i < setup.nodes.size(); ++i)
    {
        auto& node = setup.nodes[i];
        if (!node.id.value || !index.emplace(node.id, i).second || !prepareNode(setup, node))
        {
            report.failure = "地点或遭遇无效，节点 " + std::to_string(node.id.value);
            return false;
        }
    }
    if (!validLayers(setup, index) || traversal(setup.nodes, setup.entries, index).empty())
    {
        report.failure = "地图存在环、悬空道路、孤岛或无法抵达首领的地点";
        return false;
    }
    auto root = derive(setup.seed, Stream::Chapter, stage.chapter);
    root = derive(root, Stream::Template, stage.templateId);
    root = derive(root, Stream::Version, stage.algorithm);
    if (setup.world.floors > 1)
    {
        root = derive(root, Stream::Floor, setup.floor);
        if (!configureFloor(setup, index, derive(root, Stream::Exit, 0)))
        {
            report.failure = "多层地图需要唯一出口和层底候选内容";
            return false;
        }
    }
    std::vector<Node> best;
    for (std::size_t attempt = 1; attempt <= stage.maxAttempts; ++attempt)
    {
        report.attempts = attempt;
        auto state = derive(root, Stream::Layout, attempt);
        auto candidate = setup.nodes;
        layout(candidate, setup, index, state);
        const auto order = traversal(candidate, setup.entries, index);
        if (order.empty())
        {
            report.failure = "生成路线不连通";
            continue;
        }
        std::size_t missed = 0;
        bool valid = true;
        for (const auto& rule : stage.requirements)
        {
            if (satisfies(candidate, order, setup.entries, index, rule))
            {
                continue;
            }
            if (rule.preferred)
            {
                ++missed;
                continue;
            }
            report.failure = std::string(rule.everyPath ? "每条路径" : "至少一条路径") +
                             "要求节点类型 " + std::to_string(static_cast<int>(rule.kind)) +
                             " 至少出现 " + std::to_string(rule.minimum) + " 次";
            valid = false;
            break;
        }
        if (valid && (best.empty() || missed < report.missedPreferences))
        {
            best = std::move(candidate);
            report.selectedAttempt = attempt;
            report.missedPreferences = missed;
            report.mapState = state;
            if (missed == 0)
            {
                break;
            }
        }
    }
    if (best.empty())
    {
        return false;
    }
    for (auto& node : best)
    {
        node.seed = derive(root, Stream::Node, node.id.value);
        node.encounterState = derive(node.seed, Stream::Encounter, 0);
    }
    // 按最终排布计算营地收益，保证地图预告与进入后的数值完全相同。
    for (std::size_t i = 0; i < stage.floors.size(); ++i)
    {
        if (!rainRemaining(setup.world, setup.floor, i))
        {
            break;
        }
        for (const auto slot : stage.floors[i])
        {
            auto& node = best[index.at(slot)];
            if (node.kind == NodeKind::Rest)
            {
                if (node.heal > std::numeric_limits<int>::max() - setup.world.rainHeal)
                {
                    report.failure = "雨天营地恢复量溢出";
                    return false;
                }
                node.heal += setup.world.rainHeal;
            }
        }
    }
    setup.nodes = std::move(best);
    report.failure.clear();
    return true;
}

bool reveal(Node& node,
            const std::vector<RunState>& players,
            const std::vector<std::size_t>& owners,
            const RunSetup& setup)
{
    if (node.revealed)
    {
        return true;
    }
    if (!node.options.empty())
    {
        const std::set<std::size_t> participants(owners.begin(), owners.end());
        std::erase_if(node.options,
                      [&](const NodeOption& option)
                      {
                          return option.minCharacters > players.size() ||
                                 option.minParticipants > participants.size();
                      });
        if (node.options.empty())
        {
            return false;
        }
        std::ranges::sort(node.options, {}, &NodeOption::id);
        if (node.refresh.limit)
        {
            node.offerPool = node.options;
        }
        if (node.offerCount && node.options.size() > node.offerCount)
        {
            random::shuffle(node.options, node.encounterState);
            node.options.resize(node.offerCount);
        }
    }
    if (!node.encounters.empty())
    {
        std::int64_t health = 0;
        std::int64_t maximum = 0;
        for (const auto& player : players)
        {
            health += player.health;
            maximum += player.maxHealth;
        }
        std::vector<std::size_t> eligible;
        for (std::size_t i = 0; i < node.encounters.size(); ++i)
        {
            const auto& encounter = node.encounters[i];
            if (encounter.minCharacters <= players.size() &&
                health * 100 <= maximum * encounter.maxHealthPercent)
            {
                eligible.push_back(i);
            }
        }
        if (eligible.empty())
        {
            return false;
        }
        random::shuffle(eligible, node.encounterState);
        const auto& chosen = node.encounters[eligible.front()];
        node.enemies = chosen.enemies;
        node.encounterId = chosen.id;
    }
    if (setup.world.floors > 1 && !node.enemies.empty())
    {
        const bool rain = rainRemaining(setup.world, setup.floor, players.front().path.size()) > 0;
        if (!prepareEnemies(node.enemies, setup, node, rain))
        {
            return false;
        }
    }
    node.revealed = true;
    return true;
}

std::uint64_t refreshSeed(const Node& node)
{
    return derive(node.seed, Stream::Refresh, node.refreshCount + 1);
}

std::uint64_t targetSeed(const Node& node)
{
    return derive(node.seed, Stream::Target, 0);
}

std::uint64_t deckSeed(const Node& node, std::size_t seat)
{
    return derive(node.seed, Stream::Deck, seat);
}

std::uint64_t rewardSeed(const Node& node, std::size_t seat)
{
    return derive(node.seed, Stream::Reward, seat);
}
} // namespace milk::application::stage

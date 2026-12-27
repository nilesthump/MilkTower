#pragma once

#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace milk::application
{
using NodeId = std::uint32_t;

enum class NodeKind
{
    Battle,
    Rest,
    Boss
};

struct Node
{
    NodeId id;
    std::string name;
    NodeKind kind;
    std::vector<NodeId> next;
    std::vector<battle::Enemy> enemies{};
    int heal = 0;
};

struct RunSetup
{
    std::vector<battle::CardDefinition> cards;
    std::vector<battle::DefinitionId> deck;
    std::vector<Node> nodes;
    std::vector<NodeId> entries;
    std::uint64_t seed = 1;
    int maxHealth = 40;
    int energy = 3;
    int handSize = 5;
};

enum class RunPhase
{
    Map,
    Battle,
    Reward,
    Victory,
    Defeat
};

/// 每份同名牌在本局有唯一实例。path 包含当前节点，choices 只在地图阶段非空。
struct RunState
{
    RunPhase phase = RunPhase::Map;
    int health = 0;
    int maxHealth = 0;
    std::vector<battle::BattleCard> deck{};
    std::vector<NodeId> path{};
    std::vector<NodeId> choices{};
    std::vector<battle::DefinitionId> rewards{};
};

/// 单机逻辑线程独占。所有查询只借用到下一次操作，失败的选路与领奖不改变状态。
class Run
{
public:
    /// 校验整个地图、卡牌目录、起始牌组和遭遇，非法内容不创建半局。
    [[nodiscard]] static std::variant<Run, battle::Error> create(RunSetup setup);

    /// 仅允许选择当前后继。休息立即回复并回到地图，战斗等待 submit。
    [[nodiscard]] bool enter(NodeId id);
    /// 主动结束的缓冲、撤销及敌方行动均由宿主逐步提交。
    [[nodiscard]] battle::Update submit(const battle::Command& command);
    /// 从候选中选一张加入永久牌组，空值跳过。仅可提交一次。
    [[nodiscard]] bool reward(std::optional<battle::DefinitionId> choice);

    [[nodiscard]] const RunState& state() const;
    [[nodiscard]] const std::vector<Node>& nodes() const;
    [[nodiscard]] const Node* findNode(NodeId id) const;
    /// 战后领奖与终局保留最后一帧，地图上返回空指针。
    [[nodiscard]] const battle::BattleState* battleState() const;

private:
    explicit Run(RunSetup setup);
    [[nodiscard]] std::variant<battle::Battle, battle::Error> makeBattle(const Node& node) const;
    void returnToMap(const Node& node);
    void offerRewards(NodeId id);

    RunSetup mSetup;
    RunState mState;
    std::optional<battle::Battle> mBattle;
};
} // namespace milk::application

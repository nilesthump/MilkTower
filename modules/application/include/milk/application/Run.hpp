#pragma once

#include "milk/application/Economy.hpp"
#include "milk/application/World.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace milk::application
{
/// 地图中长期保存的地点标识。原始数字只在读入声明、消息和界面边界转换。
struct NodeId
{
    constexpr NodeId(std::uint32_t raw = 0)
        : value(raw)
    {
    }
    constexpr auto operator<=>(const NodeId&) const = default;
    std::uint32_t value;
};

enum class NodeKind
{
    Battle,
    Rest,
    Boss,
    Shop,
    Story,
    Treasure
};

enum class VoteUnit
{
    Participant,
    Character
};

enum class VoteMethod
{
    Host,
    Plurality,
    Unanimous
};

enum class TieBreak
{
    LowestId,
    Host
};

struct VotePolicy
{
    VoteMethod method = VoteMethod::Plurality;
    VoteUnit unit = VoteUnit::Participant;
    TieBreak tie = TieBreak::LowestId;
    /// 按参与者或角色编号索引。空表表示等权，零权重表示无资格。
    std::vector<std::uint32_t> weights{};
};

struct TransferPolicy
{
    bool betweenCharacters = false;
    bool deposit = false;
    bool withdraw = false;
};

struct Mode
{
    std::size_t minParticipants = 1;
    std::size_t maxParticipants = 2;
    std::size_t minCharacters = 1;
    std::size_t maxCharacters = 2;
    bool allowDuplicates = true;
    VotePolicy route{VoteMethod::Host};
    int startingGold = 0;
    int teamGold = 0;
    std::size_t avatarCount = 5;
    TransferPolicy transfers{};
};

enum class ResourceOwner
{
    Personal,
    Team
};

struct NodeOption
{
    std::uint32_t id;
    std::string name;
    int price = 0;
    ResourceOwner owner = ResourceOwner::Personal;
    std::size_t stock = 0;
    std::optional<battle::DefinitionId> card{};
    int heal = 0;
    int gold = 0;
    std::size_t minCharacters = 1;
    std::size_t minParticipants = 1;
    // 仅剧情使用，零为本节点结束，正数为该地点内的下一段。
    std::uint32_t next = 0;
};

struct RefreshPolicy
{
    int price = 0;
    ResourceOwner owner = ResourceOwner::Personal;
    std::size_t limit = 0;
};

struct StoryStep
{
    std::uint32_t id;
    std::string name;
    std::vector<NodeOption> options;
    std::optional<VotePolicy> decision{};
};

/// 按开局角色数选择不超过该人数的最高档。enemyLimit 为零时保留全部敌人。
struct ScaleRule
{
    std::size_t characters = 1;
    int healthPercent = 100;
    int attackPercent = 100;
    std::size_t enemyLimit = 0;
    std::size_t rewardCount = 3;
};
using ScalePolicy = std::vector<ScaleRule>;

/// 角色数与全队剩余生命百分比同时符合时进入候选集，按稳定 id 排序后采样。
struct Encounter
{
    std::uint32_t id;
    std::vector<battle::Enemy> enemies;
    std::size_t minCharacters = 1;
    int maxHealthPercent = 100;
};

struct PathRequirement
{
    NodeKind kind;
    std::size_t minimum;
    bool everyPath = true;
    bool preferred = false;
};

/// floors 为空时使用手工固定地图。否则 next 为可选边，分层生成器先选路再分配地点。
struct StageDefinition
{
    std::uint32_t chapter = 1;
    std::uint32_t templateId = 1;
    std::uint32_t algorithm = 1;
    std::size_t maxAttempts = 1;
    std::vector<std::vector<NodeId>> floors{};
    std::vector<std::size_t> shuffleFloors{};
    std::vector<PathRequirement> requirements{};
};

struct GenerationReport
{
    std::uint32_t chapter = 0;
    std::uint32_t templateId = 0;
    std::uint32_t algorithm = 0;
    std::uint64_t seed = 0;
    std::size_t startingCharacters = 0;
    std::size_t attempts = 0;
    std::size_t selectedAttempt = 0;
    std::size_t missedPreferences = 0;
    std::uint64_t mapState = 0;
    std::string failure{};
    bool operator==(const GenerationReport&) const = default;
};

struct Node
{
    NodeId id;
    std::string name;
    NodeKind kind;
    std::vector<NodeId> next;
    std::vector<battle::Enemy> enemies{};
    int heal = 0;
    std::vector<Encounter> encounters{};
    ScalePolicy scale{};
    std::uint64_t seed = 0;
    std::uint64_t encounterState = 0;
    std::uint32_t encounterId = 0;
    bool revealed = false;
    std::vector<NodeOption> options{};
    std::optional<VotePolicy> decision{};
    std::size_t offerCount = 0;
    RefreshPolicy refresh{};
    std::size_t refreshCount = 0;
    std::vector<NodeOption> offerPool{};
    std::vector<StoryStep> branches{};
    std::uint32_t storyStep = 0;
};

/// 按角色编号选择。起始牌允许重复，普通战斗的奖励候选为互异的卡牌定义。
struct Loadout
{
    std::string name;
    std::string style;
    std::vector<battle::DefinitionId> deck;
    std::vector<battle::DefinitionId> rewards;
    std::uint32_t id = 0;
    std::size_t avatar = 0;
    int bonusGold = 0;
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
    std::size_t seats = 1;
    StageDefinition stage{};
    ScalePolicy scale{};
    Mode mode{};
    std::vector<std::size_t> controllers{};
    std::vector<std::size_t> avatars{};
    /// 为空时沿用旧地图的通用起始牌组和全目录奖励池。
    std::vector<Loadout> loadouts{};
    EconomyRules economy{};
    std::vector<std::uint32_t> styles{};
    WorldRules world{};
    std::uint32_t floor = 1;
    std::vector<Node> templateNodes{};
};

enum class RunPhase
{
    Map,
    Battle,
    Reward,
    Victory,
    Defeat,
    Shop,
    Story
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
    // 未确认与已确认跳过都没有卡牌，需要单独保存确认标志。
    bool rewardConfirmed = false;
    std::optional<battle::DefinitionId> rewardChoice{};
    std::uint64_t rewardState = 0;
    int gold = 0;
    std::optional<NodeId> routeVote{};
    std::optional<std::uint32_t> option{};
    bool confirmed = false;
    Inventory inventory{};
};

/// 单机或房主的逻辑线程独占。查询只借用到下一次操作，失败的选路与领奖不改变状态。
class Run
{
public:
    /// 校验整个地图、卡牌目录、起始牌组和遭遇，非法内容不创建半局。
    [[nodiscard]] static std::variant<Run, battle::Error>
    create(RunSetup setup, GenerationReport* report = nullptr);

    /// 仅允许选择当前后继。休息立即回复并回到地图，战斗等待 submit。
    [[nodiscard]] bool enter(NodeId id);
    /// 按角色战位投票，参与者投票时合并同一操作者名下的战位。
    [[nodiscard]] bool vote(std::size_t seat, NodeId id);
    /// 选择商店或剧情选项，0 为跳过。确认后等待其余人，锁定前可以撤销确认。
    [[nodiscard]] bool choose(std::size_t seat, std::uint32_t optionId);
    [[nodiscard]] bool confirm(std::size_t seat, bool yes = true);
    /// 有人锁定购买时拒绝刷新。成功后同步扣费、更新货架并清除旧草稿。
    [[nodiscard]] bool canRefresh(std::size_t actor) const;
    [[nodiscard]] bool refresh(std::size_t actor);
    /// 仅更新控制权代次。人数缩放、角色归属和已揭示结果保持不变。
    [[nodiscard]] bool assign(std::vector<std::size_t> owners);
    /// 地图阶段转移金币。宿主先校验 actor 的控制权。队伍存取仅限本人，recipient 须等于 actor。
    [[nodiscard]] bool transfer(std::size_t actor,
                                ResourceOwner from,
                                ResourceOwner to,
                                std::size_t recipient,
                                int amount);
    /// 主动结束的缓冲、撤销及敌方行动均由宿主逐步提交。
    [[nodiscard]] battle::Update submit(const battle::Command& command);
    /// 无战位参数时操作首位。每个战位可选一张或用空值跳过，全部确认后统一发放。
    [[nodiscard]] bool reward(std::optional<battle::DefinitionId> choice);
    [[nodiscard]] bool reward(std::size_t seat, std::optional<battle::DefinitionId> choice);
    /// 当前奖励阶段该战位是否已经确认。非法战位和非奖励阶段返回 false。
    [[nodiscard]] bool rewarded(std::size_t seat) const;

    [[nodiscard]] const EconomyRules& economy() const;
    [[nodiscard]] const std::vector<int>& wallets() const;
    [[nodiscard]] int balance(std::size_t seat) const;
    [[nodiscard]] const Loadout* loadout(std::size_t seat) const;
    [[nodiscard]] const std::vector<std::uint32_t>& styles() const;
    /// 武器独立报价。商店中无人确认时，每个战位可即时买入一件。
    [[nodiscard]] GearOffer gearOffer(std::size_t seat, std::uint32_t definition) const;
    [[nodiscard]] bool buyGear(std::size_t seat, std::uint32_t definition);
    [[nodiscard]] bool equip(std::size_t seat, std::uint32_t item);
    [[nodiscard]] bool discardGear(std::size_t seat, std::uint32_t item);
    [[nodiscard]] bool removeCard(std::size_t seat, battle::CardId id);
    [[nodiscard]] bool hasOverflow() const;
    [[nodiscard]] bool validEconomy() const;
    [[nodiscard]] int attackBonus(std::size_t seat) const;
    [[nodiscard]] int openingShields(std::size_t seat) const;
    [[nodiscard]] int openingEnergy(std::size_t seat) const;
    [[nodiscard]] const std::vector<GoldChange>& ledger() const;
    [[nodiscard]] const std::vector<std::size_t>& playerIds() const;
    [[nodiscard]] std::size_t playerId(std::size_t seat) const;
    [[nodiscard]] bool bindPlayers(std::vector<std::size_t> ids);
    // 供会话在未确认阵容时持有。没有节点、牌组、钱包或随机抽取，不写入存档。
    static Run unstarted();
    [[nodiscard]] const WorldRules& world() const;
    [[nodiscard]] std::uint32_t floor() const;
    [[nodiscard]] std::uint64_t completed() const;
    [[nodiscard]] std::size_t seats() const;
    [[nodiscard]] const std::vector<std::size_t>& controllers() const;
    [[nodiscard]] const std::vector<std::size_t>& avatars() const;
    [[nodiscard]] std::uint64_t controlVersion() const;
    [[nodiscard]] int teamGold() const;
    [[nodiscard]] bool conflict() const;
    [[nodiscard]] bool canVote(std::size_t seat) const;
    [[nodiscard]] const GenerationReport& generation() const;
    [[nodiscard]] const RunState& state() const;
    /// 战位从 0 开始，越界抛出 std::out_of_range。队伍共享路线，各自持有牌组和生命值。
    [[nodiscard]] const RunState& state(std::size_t seat) const;
    [[nodiscard]] const std::vector<Node>& nodes() const;
    [[nodiscard]] const Node* findNode(NodeId id) const;
    /// 战后领奖与终局保留最后一帧，地图上返回空指针。
    [[nodiscard]] const battle::BattleState* battleState() const;

private:
    friend struct RunArchive;
    [[nodiscard]] static bool validLoadouts(const RunSetup& setup);
    explicit Run(RunSetup setup);
    [[nodiscard]] std::variant<battle::Battle, battle::Error> makeBattle(const Node& node) const;
    void returnToMap(const Node& node);
    void offerRewards(NodeId id);
    [[nodiscard]] bool commitRoute(NodeId id);
    void addCard(std::size_t seat, battle::DefinitionId definition);
    [[nodiscard]] bool resolveOptions(const Node& node);

    void initEconomy();
    void victoryIncome(bool boss);
    void grantTreasure(const Node& node);
    bool settleEconomy(const Node& node, std::optional<std::uint32_t> shared);
    std::vector<int> mWallets{};
    void changeGold(std::size_t player, int amount, GoldReason reason);
    std::vector<GoldChange> mLedger{};
    std::vector<std::size_t> mPlayerIds{};
    std::uint64_t mCompleted = 0;
    RunSetup mSetup;
    GenerationReport mGeneration;
    std::vector<RunState> mStates;
    std::optional<battle::Battle> mBattle;
    std::uint64_t mControlVersion = 1;
    int mTeamGold = 0;
    bool mConflict = false;
};
} // namespace milk::application

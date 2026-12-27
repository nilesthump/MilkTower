#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace milk::battle
{
enum class CharacterId : std::uint32_t
{
};
enum class EnemyId : std::uint32_t
{
};
enum class CardId : std::uint32_t
{
};
enum class DefinitionId : std::uint32_t
{
};
enum class ActionId : std::uint64_t
{
};
using UnitId = std::variant<CharacterId, EnemyId>;

struct Fighter
{
    int health = 20;
    int maxHealth = 20;
    int defense = 0;
    int block = 0;
    int shields = 0;
    int counterDamage = 0;
    int deathDamage = 0;
    int reviveHealth = 0;

    bool operator==(const Fighter&) const = default;
};

enum class Target
{
    Selected,
    AllEnemies
};
struct Attack
{
    int amount;
    int hits = 1;
    Target target = Target::Selected;
};
struct Draw
{
    int count;
};
struct Heal
{
    int amount;
};
struct Shield
{
    int count;
};
struct GainEnergy
{
    int amount;
    bool isTeam = false;
};
struct Drain
{
    std::size_t attackIndex;
};
struct KillReward
{
    std::size_t attackIndex;
    int amount;
};
using Step = std::variant<Attack, Draw, Heal, Shield, GainEnergy, Drain, KillReward>;

/// 首个攻击步骤起进入延迟段。结果引用以本牌步骤的零基下标表示。
struct CardDefinition
{
    DefinitionId id;
    int cost;
    std::vector<Step> steps;
    int priority = 0;
    bool exhaust = false;
};
struct BattleCard
{
    CardId id;
    DefinitionId definition;
    bool operator==(const BattleCard&) const = default;
};

struct Character
{
    CharacterId id;
    Fighter body{};
    int energy = 1;
    int energyPerTurn = 1;
    std::vector<BattleCard> hand{};
    std::vector<BattleCard> drawPile{};
    std::vector<BattleCard> discard{};
    bool hasEnded = false;
    bool hasSkipped = false;
    // 正值启用整副牌循环。零用于固定手牌的规则场景，保留原有逐回合补一张的语义。
    int handSize = 0;
    std::uint64_t shuffleState = 0;
    std::vector<BattleCard> exhausted{};
    bool operator==(const Character&) const = default;
};
struct Enemy
{
    EnemyId id;
    Fighter body{};
    int attack = 1;
    bool operator==(const Enemy&) const = default;
};

enum class StepStatus
{
    Applied,
    TargetLost,
    SourceLost,
    ConditionFailed
};
struct StepResult
{
    StepStatus status = StepStatus::Applied;
    std::int64_t healthLoss = 0;
    int kills = 0;
    int healthRestored = 0;
    std::vector<CardId> drawnCards{};
    bool operator==(const StepResult&) const = default;
};

struct PendingAction
{
    ActionId id;
    CharacterId source;
    BattleCard card;
    std::optional<EnemyId> target;
    int reservedCost;
    // 每个已处理的步骤恰好有一条记录，结果数量就是下一步游标。
    std::vector<StepResult> results{};
    bool hasAppliedEffect = false;
    bool operator==(const PendingAction&) const = default;
};

enum class Outcome
{
    Ongoing,
    Victory,
    Defeat
};
enum class Phase
{
    Choosing,
    Resolving,
    Grace,
    EnemyTurn,
    Finished
};

/// 战位由输入顺序定义。死亡保留原位，身份与容器位置彼此独立。
struct BattleState
{
    std::vector<Character> characters;
    std::vector<Enemy> enemies;
    std::vector<PendingAction> pending{};
    std::size_t firstSeat = 0;
    Phase phase = Phase::Choosing;
    Outcome outcome = Outcome::Ongoing;
    std::uint64_t turn = 1;
    std::uint64_t round = 1;
    std::uint64_t nextAction = 1;
    std::uint64_t window = 1;
    bool operator==(const BattleState&) const = default;
};

struct BattleSetup
{
    std::vector<CardDefinition> cards;
    std::vector<Character> characters;
    std::vector<Enemy> enemies;
    std::size_t firstSeat = 0;
    std::size_t budget = 4096;
};

struct Play
{
    CharacterId source;
    CardId card;
    std::optional<EnemyId> target{};
};
struct Skip
{
    CharacterId source;
};
struct EndTurn
{
    CharacterId source;
};
struct UndoEnd
{
    CharacterId source;
};
struct Expire
{
    std::uint64_t window;
};
// 敌方阶段以整段为提交单位，测试驱动器可在失败后指定新的本段预算。
struct AdvanceEnemy
{
    std::size_t budget = 0;
};
// 仅供本地驱动器恢复故障。零表示沿用原有预算。
struct RetryResolution
{
    std::size_t budget = 0;
};
using Command = std::variant<Play, Skip, EndTurn, UndoEnd, Expire, AdvanceEnemy, RetryResolution>;

enum class Error
{
    None,
    InvalidSetup,
    InvalidDefinition,
    UnknownCharacter,
    NotAvailable,
    CardNotInHand,
    InsufficientEnergy,
    InvalidTarget,
    WrongPhase,
    StaleWindow,
    BudgetExceeded,
    Overflow
};

struct Hit
{
    UnitId source;
    UnitId target;
    int healthLoss;
    int blockSpent;
    bool shieldSpent;
    bool operator==(const Hit&) const = default;
};
struct Died
{
    UnitId unit;
    bool operator==(const Died&) const = default;
};
struct Revived
{
    UnitId unit;
    bool operator==(const Revived&) const = default;
};
struct Played
{
    ActionId action;
    CharacterId source;
    CardId card;
    bool operator==(const Played&) const = default;
};
struct StepFinished
{
    ActionId action;
    std::size_t index;
    StepResult result;
    bool operator==(const StepFinished&) const = default;
};
struct Refunded
{
    ActionId action;
    CardId card;
    bool operator==(const Refunded&) const = default;
};
using Event = std::variant<Played, Hit, Died, Revived, StepFinished, Refunded>;
using Events = std::vector<Event>;
} // namespace milk::battle

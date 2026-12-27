#pragma once

#include "milk/core/BattleTypes.hpp"

#include <cstddef>
#include <optional>
#include <variant>
#include <vector>

namespace milk::battle
{
/// 返回本次已提交的事实。若登记成功后延迟段失败，accepted 为真，error 指明故障。
struct Update
{
    Error error = Error::None;
    Events events{};
    bool accepted = false;
    std::optional<ActionId> failedAction{};
    std::optional<std::size_t> failedStep{};
    std::vector<UnitId> failureChain{};
};

/// 单写者持有的独立战斗。值复制保留规则目录、牌区和待执行游标，可用于内存恢复。
class Battle
{
public:
    /// 按值接收已类型化的内容。非法引用、重复身份或无效初值会返回错误。
    [[nodiscard]] static std::variant<Battle, Error> create(BattleSetup setup);
    /// 复核稳定战场和牌区后直接接管快照，禁止再次洗牌或执行即时步骤。
    [[nodiscard]] static std::variant<Battle, Error> restore(std::vector<CardDefinition> cards,
                                                             BattleState state);

    /// 在逻辑线程串行执行。全员就绪自动结算，敌方阶段由驱动器单步推进。
    [[nodiscard]] Update submit(const Command& command);

    /// 只读借用截至下一次写入。可操作性与回合结束共用同一套判定。
    [[nodiscard]] const BattleState& state() const;
    [[nodiscard]] bool canAct(CharacterId source) const;

private:
    explicit Battle(BattleSetup setup);
    void resolve(Update& update, std::size_t budget);

    std::vector<CardDefinition> mCards;
    BattleState mState;
    std::size_t mBudget;
};
} // namespace milk::battle

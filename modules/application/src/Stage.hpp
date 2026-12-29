#pragma once

#include "milk/application/Run.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace milk::application::stage
{
/// 校验所有模板并固定本局的拓扑和规模。失败时外层丢弃整个候选 setup。
[[nodiscard]] bool generate(RunSetup& setup, GenerationReport& report);
[[nodiscard]] ScaleRule scaling(const RunSetup& setup, const Node& node);
/// 只处理候选节点，调用者在创建战斗成功后提交并保留抽出的敌群。
[[nodiscard]] bool reveal(Node& node,
                          const std::vector<RunState>& players,
                          const std::vector<std::size_t>& owners,
                          const RunSetup& setup);
[[nodiscard]] std::uint64_t refreshSeed(const Node& node);
[[nodiscard]] std::uint64_t targetSeed(const Node& node);
[[nodiscard]] std::uint64_t deckSeed(const Node& node, std::size_t seat);
[[nodiscard]] std::uint64_t rewardSeed(const Node& node, std::size_t seat);
} // namespace milk::application::stage

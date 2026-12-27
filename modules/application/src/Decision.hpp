#pragma once

#include "milk/application/Run.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace milk::application::decision
{
/// 补全默认控制者与角色定义，并检查所有可能的选项和表决规则。
[[nodiscard]] bool prepare(RunSetup& setup);
[[nodiscard]] bool validFlow(const Node& node);
[[nodiscard]] std::optional<Node> continuation(const Node& current,
                                               std::uint32_t next,
                                               const std::vector<RunState>& states,
                                               const std::vector<std::size_t>& owners);
} // namespace milk::application::decision

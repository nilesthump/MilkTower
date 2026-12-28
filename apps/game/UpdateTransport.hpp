#pragma once

#include "milk/presentation/UpdatePanel.hpp"

#include <atomic>

namespace milk::game
{
// 更新工作线程持有取消标记直至返回。只访问固定 HTTPS 地址，取消或失败时返回空结果。
[[nodiscard]] presentation::UpdateResponse fetchUpdate(const std::atomic_bool& cancelled);
} // namespace milk::game

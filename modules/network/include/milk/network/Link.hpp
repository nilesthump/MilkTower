#pragma once

#include "milk/ports/Link.hpp"

#include <memory>

namespace milk::network
{
/// 创建未连接的局域网适配器，由调用方在同一线程持有和驱动。
[[nodiscard]] std::unique_ptr<ports::Link> makeLink();
} // namespace milk::network

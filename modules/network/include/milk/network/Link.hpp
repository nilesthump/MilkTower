#pragma once

#include "milk/ports/Link.hpp"

#include <memory>

namespace milk::network
{
/// 创建未连接的局域网适配器，由调用方在同一线程持有和驱动。
[[nodiscard]] std::unique_ptr<ports::ILink> makeLink();

/// 在首次建房、搜索或加入时启动一个 Asio 工作线程。网络进度不依赖画面刷新。
[[nodiscard]] std::unique_ptr<ports::ILink> makeThreadedLink();
} // namespace milk::network

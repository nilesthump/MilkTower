#pragma once

#include "milk/ports/Channel.hpp"

namespace milk::network
{
/// 只装配适配器。选择创建或加入之后才打开套接字。
[[nodiscard]] ports::Channel makeChannel();
} // namespace milk::network

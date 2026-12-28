#pragma once

#include <string>

namespace milk::game
{
// 仅由更新工作线程调用。读取固定站点的小型清单，超时、重定向或其他错误均返回空串。
[[nodiscard]] std::string fetchUpdate();
} // namespace milk::game

#pragma once

#include "milk/content/RuleCatalog.hpp"

#include <iosfwd>

namespace milk::headless
{
/// 同步进行一场单角色战斗，借用目录和输入输出流。正常终局或退出返回 0。
[[nodiscard]] int
play(const content::RuleCatalog& catalog, std::istream& input, std::ostream& output);
} // namespace milk::headless

#pragma once

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"

#include <filesystem>
#include <string>
#include <variant>

namespace milk::game
{
/// 启动时装配静态分层地图。返回错误时不发布部分楼层，合法路径由 Run 最终校验。
std::variant<application::RunSetup, std::string> loadTower(const std::filesystem::path& file,
                                                           const content::RuleCatalog& catalog);
} // namespace milk::game

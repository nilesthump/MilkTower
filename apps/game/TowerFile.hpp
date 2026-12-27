#pragma once

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"

#include <filesystem>
#include <string>
#include <variant>

namespace milk::game
{
/// 读取 v1 固定地图或 v2 分层模板。Run 获得实际局种子后生成并校验可玩路径。
std::variant<application::RunSetup, std::string> loadTower(const std::filesystem::path& file,
                                                           const content::RuleCatalog& catalog);
} // namespace milk::game

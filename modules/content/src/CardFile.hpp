#pragma once

#include "milk/core/BattleTypes.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace milk::content
{
struct NamedCard
{
    battle::CardDefinition definition;
    std::string name;
};

/// 只供目录加载器调用。由边界将解析失败转换为带文件位置的 LoadError。
std::vector<NamedCard> readCardFile(const std::filesystem::path& file, std::size_t& remainingBytes);
} // namespace milk::content

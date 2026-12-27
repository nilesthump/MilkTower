#pragma once

#include "milk/application/Run.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace milk::game
{
using CatalogNames = std::map<battle::DefinitionId, std::string>;
using Content = std::pair<application::RunSetup, CatalogNames>;
std::string bundle(const std::filesystem::path& root);
std::optional<Content> loadBundle(std::string_view bytes, const std::filesystem::path& scratch);
} // namespace milk::game

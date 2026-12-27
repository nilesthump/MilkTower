#pragma once

#include "milk/core/BattleTypes.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace milk::content
{
struct LoadError
{
    std::filesystem::path file;
    std::string field;
    std::string message;
};

/// 整批校验后发布的只读规则。返回的引用、指针和字符串视图与该快照同寿命。
class RuleCatalog
{
public:
    [[nodiscard]] const std::vector<battle::CardDefinition>& cards() const;
    /// 未知定义返回空指针，名称查询返回空字符串。
    [[nodiscard]] const battle::CardDefinition* find(battle::DefinitionId id) const;
    [[nodiscard]] std::string_view name(battle::DefinitionId id) const;
    [[nodiscard]] bool requiresTarget(battle::DefinitionId id) const;

private:
    friend class CatalogLoader;
    std::vector<battle::CardDefinition> mCards;
    std::map<battle::DefinitionId, std::string> mNames;
};

/// 装配线程独占。成功后整个目录一起替换，已持有的旧快照不随重载改变。
class CatalogLoader
{
public:
    /// 只加载本目录的 .json 文件。失败返回第一个错误，保留上一版目录。
    [[nodiscard]] std::optional<LoadError> reload(const std::filesystem::path& directory);
    /// 首次加载成功前返回空指针。读者持有副本即可跨重载使用。
    [[nodiscard]] std::shared_ptr<const RuleCatalog> current() const;

private:
    std::shared_ptr<const RuleCatalog> mCurrent;
};
} // namespace milk::content

#include "milk/content/RuleCatalog.hpp"

#include "CardFile.hpp"

#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace milk::content
{
namespace
{
namespace fs = std::filesystem;
constexpr std::size_t kMaxFiles = 128;
constexpr std::size_t kMaxCards = 1024;
constexpr std::size_t kMaxPackageBytes = 8 * 1024 * 1024;

std::vector<fs::path> filesIn(const fs::path& directory)
{
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(directory))
    {
        if (entry.path().extension() != ".json")
        {
            continue;
        }
        if (!fs::is_regular_file(entry.symlink_status()))
        {
            throw LoadError{entry.path(), "$", "仅支持普通 JSON 文件"};
        }
        if (files.size() >= kMaxFiles)
        {
            throw LoadError{directory, "$", "目录文件数超过 " + std::to_string(kMaxFiles)};
        }
        files.push_back(entry.path());
    }
    if (files.empty())
    {
        throw LoadError{directory, "$", "未找到 .json 规则文件"};
    }
    std::ranges::sort(files);
    return files;
}
} // namespace

std::optional<LoadError> CatalogLoader::reload(const fs::path& directory)
{
    auto candidate = std::make_shared<RuleCatalog>();
    try
    {
        std::size_t remainingBytes = kMaxPackageBytes;
        for (const auto& file : filesIn(directory))
        {
            auto batch = readCardFile(file, remainingBytes);
            if (batch.size() > kMaxCards - candidate->mCards.size())
            {
                return LoadError{file, "$.cards", "卡牌总数超过 " + std::to_string(kMaxCards)};
            }
            for (auto& card : batch)
            {
                const auto id = card.definition.id;
                if (!candidate->mNames.emplace(id, std::move(card.name)).second)
                {
                    return LoadError{file,
                                     "$.cards",
                                     "重复卡牌 ID " +
                                         std::to_string(static_cast<std::uint32_t>(id))};
                }
                candidate->mCards.push_back(std::move(card.definition));
            }
        }
    }
    catch (const LoadError& error)
    {
        return error;
    }
    catch (const fs::filesystem_error& error)
    {
        return LoadError{error.path1().empty() ? directory : error.path1(),
                         "$",
                         error.code().message()};
    }
    // 输出顺序仅取决于定义 ID。文件改名和操作系统枚举次序不影响默认起手。
    std::ranges::sort(candidate->mCards, {}, &battle::CardDefinition::id);
    mCurrent = std::move(candidate);
    return std::nullopt;
}

std::shared_ptr<const RuleCatalog> CatalogLoader::current() const
{
    return mCurrent;
}

const std::vector<battle::CardDefinition>& RuleCatalog::cards() const
{
    return mCards;
}

const battle::CardDefinition* RuleCatalog::find(battle::DefinitionId id) const
{
    const auto it = std::ranges::lower_bound(mCards, id, {}, &battle::CardDefinition::id);
    return it != mCards.end() && it->id == id ? &*it : nullptr;
}

std::string_view RuleCatalog::name(battle::DefinitionId id) const
{
    const auto found = mNames.find(id);
    return found == mNames.end() ? std::string_view{} : std::string_view{found->second};
}

bool RuleCatalog::requiresTarget(battle::DefinitionId id) const
{
    const auto* card = find(id);
    return card && std::ranges::any_of(card->steps,
                                       [](const battle::Step& step)
                                       {
                                           const auto* attack = std::get_if<battle::Attack>(&step);
                                           return attack &&
                                                  attack->target == battle::Target::Selected;
                                       });
}
} // namespace milk::content

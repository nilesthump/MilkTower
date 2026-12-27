#include "Package.hpp"
#include "TowerFile.hpp"
#include "milk/ports/Fields.hpp"
#include "milk/ports/Store.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

namespace milk::game
{
namespace
{
namespace fs = std::filesystem;
std::string read(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        throw std::runtime_error("读取规则包失败");
    }
    return {std::istreambuf_iterator<char>(file), {}};
}
void write(const fs::path& path, std::string_view bytes)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    file.close();
    if (!file)
    {
        throw std::runtime_error("无法写入规则包");
    }
}
struct TempFolder
{
    fs::path path;
    ~TempFolder()
    {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};
} // namespace
std::string bundle(const fs::path& root)
{
    std::vector<fs::path> names;
    for (const auto& file : fs::directory_iterator(root / "cards"))
    {
        if (file.path().extension() == ".json" && fs::is_regular_file(file.symlink_status()))
        {
            names.push_back(file.path());
        }
    }
    std::ranges::sort(names);
    std::vector<std::string> cards;
    for (const auto& name : names)
    {
        cards.push_back(read(name));
    }
    return ports::pack(std::uint32_t{1}, read(root / "tower.json"), cards);
}

std::optional<Content> loadBundle(std::string_view bytes, const fs::path& scratch)
{
    try
    {
        std::uint32_t version = 0;
        std::string tower;
        std::vector<std::string> cards;
        if (bytes.size() > 500 * 1024 || !ports::unpack(bytes, version, tower, cards) ||
            version != 1 || cards.empty() || cards.size() > 128)
        {
            return {};
        }
        // 目录、文件名和扩展名都由接收端分配。只接收声明数据，复用预装包的完整校验流程。
        fs::create_directories(scratch);
        fs::path dir;
        for (unsigned i = 0; i < 64; ++i)
        {
            auto path = scratch / (ports::digest(bytes) + "-" + std::to_string(i));
            if (fs::create_directory(path))
            {
                dir = std::move(path);
                break;
            }
        }
        if (dir.empty())
        {
            return {};
        }
        TempFolder cleanup{dir};
        const auto files = dir / "cards";
        fs::create_directory(files);
        write(dir / "tower.json", tower);
        for (std::size_t i = 0; i < cards.size(); ++i)
        {
            write(files / (std::to_string(1000 + i) + ".json"), cards[i]);
        }
        content::CatalogLoader loader;
        if (loader.reload(files))
        {
            return {};
        }
        auto catalog = loader.current();
        auto loaded = loadTower(dir / "tower.json", *catalog);
        auto* setup = std::get_if<application::RunSetup>(&loaded);
        if (!setup || setup->mode.minCharacters > 5 || setup->mode.avatarCount > 5 ||
            setup->mode.minParticipants > 2)
        {
            return {};
        }
        auto trial = *setup;
        trial.seats = std::max(trial.mode.minParticipants, trial.mode.minCharacters);
        for (std::size_t i = 0; i < trial.seats; ++i)
        {
            trial.controllers.push_back(i % trial.mode.minParticipants);
        }
        if (!std::holds_alternative<application::Run>(application::Run::create(std::move(trial))))
        {
            return {};
        }
        CatalogNames names;
        for (const auto& definition : catalog->cards())
        {
            names.emplace(definition.id, catalog->name(definition.id));
        }
        return Content{std::move(*setup), std::move(names)};
    }
    catch (const std::exception&)
    {
        return {};
    }
}
} // namespace milk::game

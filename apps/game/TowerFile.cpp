#include "TowerFile.hpp"

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"
#include "milk/core/BattleTypes.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::game
{
namespace
{
using Json = nlohmann::json;

std::uint32_t number(const Json& value, unsigned min = 1, unsigned max = UINT32_MAX)
{
    if (!value.is_number_integer() || value.get<std::uint64_t>() < min ||
        value.get<std::uint64_t>() > max)
    {
        throw std::invalid_argument("地图数值超出范围");
    }
    return value.get<std::uint32_t>();
}

int stat(const Json& value, unsigned min = 1, unsigned max = 10000)
{
    return static_cast<int>(number(value, min, max));
}

const Json& list(const Json& value, std::size_t min, std::size_t max)
{
    if (!value.is_array() || value.size() < min || value.size() > max)
    {
        throw std::invalid_argument("地图列表长度无效");
    }
    return value;
}

std::vector<application::NodeId> links(const Json& array)
{
    std::vector<application::NodeId> result;
    for (const auto& id : list(array, 0, 2))
    {
        result.push_back(number(id));
    }
    return result;
}

application::Node readNode(const Json& item)
{
    using application::NodeKind;
    application::Node node{number(item.at("id")),
                           item.at("name").get<std::string>(),
                           NodeKind::Battle,
                           links(item.at("next"))};
    if (node.name.empty() || node.name.size() > 24)
    {
        throw std::invalid_argument("节点名为空或过长");
    }
    const auto kind = item.at("kind").get<std::string>();
    if (kind == "rest")
    {
        node.kind = NodeKind::Rest;
        node.heal = stat(item.at("heal"));
        return node;
    }
    if (kind != "battle" && kind != "boss")
    {
        throw std::invalid_argument("未知节点类型");
    }
    node.kind = kind == "boss" ? NodeKind::Boss : NodeKind::Battle;
    std::uint32_t id = 1;
    for (const auto& enemy : list(item.at("enemies"), 1, 2))
    {
        const int hp = stat(enemy.at("health"));
        const int defense = enemy.contains("defense") ? stat(enemy.at("defense"), 0) : 0;
        node.enemies.push_back(
            {battle::EnemyId{id++}, {hp, hp, defense}, stat(enemy.at("attack"))});
    }
    return node;
}
} // namespace

std::variant<application::RunSetup, std::string> loadTower(const std::filesystem::path& file,
                                                           const content::RuleCatalog& catalog)
{
    try
    {
        std::ifstream stream(file, std::ios::binary);
        if (!stream || std::filesystem::file_size(file) > 65536)
        {
            return "无法读取 tower.json 或超过 64 KiB";
        }
        const auto doc = Json::parse(stream);
        static_cast<void>(stat(doc.at("schemaVersion"), 1, 1));
        application::RunSetup setup;
        setup.cards = catalog.cards();
        setup.energy = stat(doc.at("energy"));
        setup.handSize = stat(doc.at("handSize"), 1, 10);
        setup.maxHealth = stat(doc.at("maxHealth"));
        setup.entries = links(doc.at("entries"));
        for (const auto& card : list(doc.at("deck"), 1, 100))
        {
            const battle::DefinitionId id{number(card)};
            if (!catalog.find(id))
            {
                return "初始牌组引用未知卡牌 " + card.dump();
            }
            setup.deck.push_back(id);
        }
        const auto& floors = list(doc.at("floors"), 2, 5);
        for (std::size_t i = 0; i < floors.size(); ++i)
        {
            for (const auto& item : list(floors.at(i), 1, 2))
            {
                auto node = readNode(item);
                if ((i == 0) != (std::ranges::find(setup.entries, node.id) != setup.entries.end()))
                {
                    return "入口必须恰好覆盖首层";
                }
                if ((node.kind == application::NodeKind::Boss) != (i + 1 == floors.size()))
                {
                    return "仅最后一层可放首领";
                }
                for (auto next : node.next)
                {
                    bool found = false;
                    for (const auto& target : list(floors.at(i + 1), 1, 2))
                    {
                        found |= number(target.at("id")) == next;
                    }
                    if (!found)
                    {
                        return "道路必须通向下一层";
                    }
                }
                setup.nodes.push_back(std::move(node));
            }
        }
        return setup;
    }
    catch (const std::exception& error)
    {
        return std::string{"tower.json: "} + error.what();
    }
}
} // namespace milk::game

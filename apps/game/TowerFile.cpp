#include "TowerFile.hpp"
#include "EconomyFile.hpp"
#include "WorldFile.hpp"

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"
#include "milk/core/BattleTypes.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace milk::game
{
namespace
{
using Json = nlohmann::json;

void check(const Json& value, std::initializer_list<std::string_view> fields)
{
    if (!value.is_object())
    {
        throw std::invalid_argument("地图条目应为对象");
    }
    for (auto it = value.begin(); it != value.end(); ++it)
    {
        if (std::ranges::find(fields, it.key()) == fields.end())
        {
            throw std::invalid_argument("未知地图字段 " + it.key());
        }
    }
}

Json parse(std::ifstream& stream)
{
    std::vector<std::set<std::string>> keys;
    return Json::parse(stream,
                       [&](int depth, Json::parse_event_t event, Json& value)
                       {
                           if (depth > 16)
                           {
                               throw std::invalid_argument("地图嵌套过深");
                           }
                           if (event == Json::parse_event_t::object_start)
                           {
                               keys.emplace_back();
                           }
                           else if (event == Json::parse_event_t::object_end)
                           {
                               keys.pop_back();
                           }
                           else if (event == Json::parse_event_t::key &&
                                    !keys.back().insert(value.get<std::string>()).second)
                           {
                               throw std::invalid_argument("重复的地图字段 " + value.dump());
                           }
                           return true;
                       });
}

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

application::NodeKind readKind(const Json& value)
{
    using application::NodeKind;
    if (value == "battle")
    {
        return NodeKind::Battle;
    }
    if (value == "rest")
    {
        return NodeKind::Rest;
    }
    if (value == "boss")
    {
        return NodeKind::Boss;
    }
    if (value == "shop")
    {
        return NodeKind::Shop;
    }
    if (value == "story")
    {
        return NodeKind::Story;
    }
    throw std::invalid_argument("未知节点类型");
}

application::ScalePolicy readScale(const Json& array)
{
    application::ScalePolicy policy;
    for (const auto& tier : list(array, 1, 16))
    {
        check(tier, {"characters", "healthPercent", "attackPercent", "enemyLimit", "rewardCount"});
        const auto count = number(tier.at("characters"), 1, 16);
        if (policy.empty() ? count != 1 : count <= policy.back().characters)
        {
            throw std::invalid_argument("规模档位须从一个角色开始并严格递增");
        }
        policy.push_back({count,
                          stat(tier.at("healthPercent")),
                          stat(tier.at("attackPercent"), 0),
                          number(tier.at("enemyLimit"), 1, 2),
                          number(tier.at("rewardCount"), 1, 3)});
    }
    return policy;
}

application::StageDefinition readStage(const Json& item)
{
    check(item,
          {"chapter", "templateId", "algorithm", "maxAttempts", "shuffleFloors", "requirements"});
    application::StageDefinition stage;
    stage.chapter = number(item.at("chapter"));
    stage.templateId = number(item.at("templateId"));
    stage.algorithm = number(item.at("algorithm"), 1, 1);
    stage.maxAttempts = number(item.at("maxAttempts"), 1, 64);
    for (const auto& index : list(item.at("shuffleFloors"), 0, 5))
    {
        stage.shuffleFloors.push_back(number(index, 1, 5));
    }
    for (const auto& requirement : list(item.at("requirements"), 0, 16))
    {
        check(requirement, {"kind", "minimum", "everyPath", "preferred"});
        stage.requirements.push_back({readKind(requirement.at("kind")),
                                      number(requirement.at("minimum"), 1, 5),
                                      requirement.at("everyPath").get<bool>(),
                                      requirement.value("preferred", false)});
    }
    return stage;
}

int signedStat(const Json& value)
{
    if (!value.is_number_integer() ||
        (value.is_number_unsigned() && value.get<std::uint64_t>() > 10000) ||
        value.get<std::int64_t>() < -10000 || value.get<std::int64_t>() > 10000)
    {
        throw std::invalid_argument("反应顺序超出范围");
    }
    return value.get<int>();
}

battle::ReactionRule readReaction(const Json& entry)
{
    check(entry, {"kind", "priority", "remaining", "amount", "stage", "when", "effect"});
    const auto kind = entry.at("kind").get<std::string>();
    if (kind != "counter" && kind != "death")
    {
        throw std::invalid_argument("未知敌人反应");
    }
    using battle::Condition;
    using battle::ReactionEffect;
    const auto when = entry.value("when", std::string{"always"});
    auto condition = Condition::Always;
    if (when == "damaged")
    {
        condition = Condition::Damaged;
    }
    else if (when == "wounded")
    {
        condition = Condition::Wounded;
    }
    else if (when == "shielded")
    {
        condition = Condition::Shielded;
    }
    else if (when != "always")
    {
        throw std::invalid_argument("未知反应条件");
    }
    const auto action = entry.value("effect", std::string{"damage"});
    auto effect = ReactionEffect::Damage;
    if (action == "summon")
    {
        effect = ReactionEffect::Summon;
    }
    else if (kind == "counter" && action == "heal")
    {
        effect = ReactionEffect::Heal;
    }
    else if (kind == "counter" && action == "shield")
    {
        effect = ReactionEffect::Shield;
    }
    else if (action != "damage")
    {
        throw std::invalid_argument("该反应不支持指定效果");
    }
    return {kind == "counter" ? battle::ReactionKind::Counter : battle::ReactionKind::Death,
            entry.contains("priority") ? signedStat(entry.at("priority")) : 0,
            stat(entry.at("remaining")),
            stat(entry.at("amount")),
            entry.contains("stage") ? signedStat(entry.at("stage")) : 0,
            condition,
            effect};
}

std::vector<battle::Enemy> readEnemies(const Json& array, bool boss, bool modern)
{
    std::vector<battle::Enemy> enemies;
    std::uint32_t id = 1;
    for (const auto& enemy : list(array, 1, 2))
    {
        check(enemy, {"health", "defense", "attack", "reactions", "species"});
        if (!modern && enemy.contains("species"))
        {
            throw std::invalid_argument("怪物种类需要规则格式 3");
        }
        const int hp = stat(enemy.at("health"));
        const int defense = enemy.contains("defense") ? stat(enemy.at("defense"), 0) : 0;
        auto& entity = enemies.emplace_back();
        entity.id = battle::EnemyId{id++};
        entity.body.health = hp;
        entity.body.maxHealth = hp;
        entity.body.defense = defense;
        entity.attack = stat(enemy.at("attack"));
        if (enemy.contains("species"))
        {
            enemies.back().species = milk::worldfile::species(enemy.at("species"));
        }
        else
        {
            enemies.back().species = boss                  ? battle::Species::King
                                     : enemies.size() == 2 ? battle::Species::Bat
                                                           : battle::Species::Mushroom;
        }
        if (enemy.contains("reactions"))
        {
            for (const auto& entry : list(enemy.at("reactions"), 1, 64))
            {
                enemies.back().body.reactions.push_back(readReaction(entry));
            }
        }
    }
    return enemies;
}

application::VotePolicy readPolicy(const Json& item)
{
    using namespace application;
    check(item, {"method", "unit", "tie", "weights"});
    VotePolicy policy;
    const auto method = item.at("method").get<std::string>();
    if (method == "unanimous")
    {
        policy.method = VoteMethod::Unanimous;
    }
    else if (method == "host")
    {
        policy.method = VoteMethod::Host;
    }
    else if (method != "plurality")
    {
        throw std::invalid_argument("未注册的表决方式");
    }
    const auto unit = item.at("unit").get<std::string>();
    const auto tie = item.at("tie").get<std::string>();
    if ((unit != "participant" && unit != "character") || (tie != "host" && tie != "lowestId"))
    {
        throw std::invalid_argument("表决单位或平票策略无效");
    }
    policy.unit = unit == "participant" ? VoteUnit::Participant : VoteUnit::Character;
    policy.tie = tie == "host" ? TieBreak::Host : TieBreak::LowestId;
    if (item.contains("weights"))
    {
        for (const auto& weight : list(item.at("weights"), 1, 64))
        {
            policy.weights.push_back(number(weight, 0));
        }
    }
    return policy;
}

application::Mode readMode(const Json& item)
{
    check(item,
          {"minParticipants",
           "maxParticipants",
           "minCharacters",
           "maxCharacters",
           "allowDuplicates",
           "route",
           "startingGold",
           "teamGold",
           "avatarCount",
           "transfers"});
    application::Mode mode;
    mode.minParticipants = number(item.at("minParticipants"), 1, 64);
    mode.maxParticipants = number(item.at("maxParticipants"), 1, 64);
    mode.minCharacters = number(item.at("minCharacters"), 1, 64);
    mode.maxCharacters = number(item.at("maxCharacters"), 1, 64);
    mode.allowDuplicates = item.at("allowDuplicates").get<bool>();
    mode.route = readPolicy(item.at("route"));
    mode.startingGold = stat(item.at("startingGold"), 0);
    mode.teamGold = item.contains("teamGold") ? stat(item.at("teamGold"), 0) : 0;
    mode.avatarCount = number(item.at("avatarCount"), 1, 5);
    if (item.contains("transfers"))
    {
        const auto& transfers = item.at("transfers");
        check(transfers, {"betweenCharacters", "deposit", "withdraw"});
        mode.transfers.betweenCharacters = transfers.value("betweenCharacters", false);
        mode.transfers.deposit = transfers.value("deposit", false);
        mode.transfers.withdraw = transfers.value("withdraw", false);
    }
    if (mode.minParticipants > mode.maxParticipants || mode.minCharacters > mode.maxCharacters ||
        mode.maxParticipants > mode.maxCharacters ||
        (!mode.allowDuplicates && mode.maxCharacters > mode.avatarCount))
    {
        throw std::invalid_argument("模式人数或角色范围无效");
    }
    return mode;
}

std::vector<battle::DefinitionId>
readCards(const Json& entries, const content::RuleCatalog& catalog, bool rewards)
{
    std::vector<battle::DefinitionId> result;
    std::set<battle::DefinitionId> seen;
    for (const auto& card : list(entries, 1, 100))
    {
        const battle::DefinitionId id{number(card)};
        const auto* definition = catalog.find(id);
        if (!definition)
        {
            throw std::invalid_argument("牌组引用未知卡牌 " + card.dump());
        }
        if (rewards && (definition->kind != battle::ActionKind::Card || !seen.insert(id).second))
        {
            throw std::invalid_argument("奖励必须是互异的卡牌 " + card.dump());
        }
        result.push_back(id);
    }
    return result;
}

std::string readLabel(const Json& field)
{
    auto text = field.get<std::string>();
    if (text.size() > 24 || text.find_first_not_of(' ') == text.npos ||
        std::ranges::any_of(text,
                            [](unsigned char c)
                            {
                                return c < 32 || c == 127;
                            }))
    {
        throw std::invalid_argument("牌组名和玩法提示应为 1 到 24 字节的可见文本");
    }
    return text;
}

std::vector<application::Loadout>
readLoadouts(const Json& entries, const content::RuleCatalog& catalog, std::size_t avatarCount)
{
    std::vector<application::Loadout> result;
    for (const auto& kit : list(entries, avatarCount, 32))
    {
        check(kit, {"name", "style", "deck", "rewards", "id", "avatar", "bonusGold"});
        result.push_back({readLabel(kit.at("name")),
                          readLabel(kit.at("style")),
                          readCards(kit.at("deck"), catalog, false),
                          readCards(kit.at("rewards"), catalog, true)});
        readStyle(kit, result.back());
    }
    return result;
}

application::NodeOption readOption(const Json& item, const content::RuleCatalog& catalog)
{
    check(item,
          {"id",
           "name",
           "price",
           "owner",
           "stock",
           "card",
           "heal",
           "gold",
           "minCharacters",
           "minParticipants",
           "next"});
    application::NodeOption option{number(item.at("id")), item.at("name").get<std::string>()};
    const auto owner = item.value("owner", std::string{"personal"});
    if (option.name.empty() || option.name.size() > 48 || (owner != "personal" && owner != "team"))
    {
        throw std::invalid_argument("选项名称或资源归属无效");
    }
    option.owner =
        owner == "team" ? application::ResourceOwner::Team : application::ResourceOwner::Personal;
    option.next = item.contains("next") ? number(item.at("next"), 0) : 0;
    option.price = item.contains("price") ? stat(item.at("price"), 0) : 0;
    option.stock = item.contains("stock") ? number(item.at("stock"), 0, 64) : 0;
    option.gold = item.contains("gold") ? stat(item.at("gold"), 0) : 0;
    option.heal = item.contains("heal") ? stat(item.at("heal"), 0) : 0;
    option.minCharacters =
        item.contains("minCharacters") ? number(item.at("minCharacters"), 1, 64) : 1;
    option.minParticipants =
        item.contains("minParticipants") ? number(item.at("minParticipants"), 1, 64) : 1;
    if (item.contains("card"))
    {
        option.card = battle::DefinitionId{number(item.at("card"))};
        if (!catalog.find(*option.card))
        {
            throw std::invalid_argument("选项引用未知卡牌");
        }
    }
    return option;
}

application::RefreshPolicy readRefresh(const Json& item)
{
    check(item, {"price", "owner", "limit"});
    const auto owner = item.at("owner").get<std::string>();
    if (owner != "personal" && owner != "team")
    {
        throw std::invalid_argument("刷新费用归属无效");
    }
    return {stat(item.at("price")),
            owner == "team" ? application::ResourceOwner::Team
                            : application::ResourceOwner::Personal,
            number(item.at("limit"), 1, 16)};
}

application::StoryStep readBranch(const Json& item, const content::RuleCatalog& catalog)
{
    check(item, {"id", "name", "options", "decision"});
    application::StoryStep branch{number(item.at("id")), item.at("name").get<std::string>(), {}};
    if (branch.name.empty() || branch.name.size() > 24)
    {
        throw std::invalid_argument("剧情段名为空或过长");
    }
    if (item.contains("decision"))
    {
        branch.decision = readPolicy(item.at("decision"));
    }
    for (const auto& option : list(item.at("options"), 1, 3))
    {
        branch.options.push_back(readOption(option, catalog));
    }
    return branch;
}

application::Node
readNode(const Json& item, bool generated, const content::RuleCatalog& catalog, bool modern)
{
    application::Node node{number(item.at("id")),
                           item.at("name").get<std::string>(),
                           readKind(item.at("kind")),
                           links(item.at("next"))};
    if (node.name.empty() || node.name.size() > 24)
    {
        throw std::invalid_argument("节点名为空或过长");
    }
    if (generated &&
        (node.kind == application::NodeKind::Shop || node.kind == application::NodeKind::Story))
    {
        if (node.kind == application::NodeKind::Shop)
        {
            check(item, {"id", "name", "kind", "next", "options", "offerCount", "refresh"});
            if (item.contains("refresh"))
            {
                node.refresh = readRefresh(item.at("refresh"));
            }
        }
        else
        {
            check(item,
                  {"id", "name", "kind", "next", "options", "decision", "offerCount", "branches"});
            if (item.contains("branches"))
            {
                for (const auto& branch : list(item.at("branches"), 1, 16))
                {
                    node.branches.push_back(readBranch(branch, catalog));
                }
            }
        }
        if (item.contains("decision"))
        {
            node.decision = readPolicy(item.at("decision"));
        }
        node.offerCount = item.contains("offerCount") ? number(item.at("offerCount"), 1, 3) : 0;
        for (const auto& option : list(item.at("options"), 1, node.offerCount ? 16 : 3))
        {
            node.options.push_back(readOption(option, catalog));
        }
        return node;
    }
    if (node.kind == application::NodeKind::Rest)
    {
        check(item, {"id", "name", "kind", "next", "heal"});
        node.heal = stat(item.at("heal"));
        return node;
    }
    if (!generated)
    {
        check(item, {"id", "name", "kind", "next", "enemies"});
    }
    check(item, {"id", "name", "kind", "next", "enemies", "encounters", "scale"});
    if (item.contains("scale"))
    {
        node.scale = readScale(item.at("scale"));
    }
    if (item.contains("enemies") == item.contains("encounters"))
    {
        throw std::invalid_argument("战斗地点必须在固定敌人和遭遇池中选一种");
    }
    if (item.contains("enemies"))
    {
        node.enemies =
            readEnemies(item.at("enemies"), node.kind == application::NodeKind::Boss, modern);
        return node;
    }
    std::set<std::uint32_t> ids;
    bool fallback = false;
    for (const auto& entry : list(item.at("encounters"), 1, 16))
    {
        check(entry, {"id", "enemies", "minCharacters", "maxHealthPercent"});
        const auto id = number(entry.at("id"));
        if (!ids.insert(id).second)
        {
            throw std::invalid_argument("遭遇编号重复");
        }
        const auto count =
            entry.contains("minCharacters") ? number(entry.at("minCharacters"), 1, 16) : 1;
        const int health =
            entry.contains("maxHealthPercent") ? stat(entry.at("maxHealthPercent"), 1, 100) : 100;
        fallback |= count == 1 && health == 100;
        node.encounters.push_back(
            {id,
             readEnemies(entry.at("enemies"), node.kind == application::NodeKind::Boss, modern),
             count,
             health});
    }
    if (!fallback)
    {
        throw std::invalid_argument("遭遇池缺少无条件候选");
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
        const auto doc = parse(stream);
        const auto schema = stat(doc.at("schemaVersion"), 1, 3);
        const bool generated = schema >= 2;
        application::RunSetup setup;
        if (generated)
        {
            check(doc,
                  {"schemaVersion",
                   "maxHealth",
                   "energy",
                   "handSize",
                   "entries",
                   "deck",
                   "loadouts",
                   "floors",
                   "stage",
                   "mode",
                   "scale",
                   "economy",
                   "world"});
            if (schema == 3)
            {
                setup.world = milk::worldfile::read(doc.at("world"));
                setup.economy = readEconomy(doc.at("economy"));
            }
            else if (doc.contains("world") || doc.contains("economy"))
            {
                throw std::invalid_argument("分层地图与玩家经济需要规则格式 3");
            }
            if (schema == 3 && !doc.contains("loadouts"))
            {
                return "新版地图缺少角色流派";
            }
            setup.stage = readStage(doc.at("stage"));
            setup.mode = readMode(doc.at("mode"));
            setup.scale = readScale(doc.at("scale"));
            if (doc.contains("loadouts"))
            {
                setup.loadouts = readLoadouts(doc.at("loadouts"), catalog, setup.mode.avatarCount);
                if (schema == 3)
                {
                    std::set<std::uint32_t> ids;
                    std::set<std::size_t> avatars;
                    for (const auto& kit : setup.loadouts)
                    {
                        if (!kit.id || !ids.insert(kit.id).second ||
                            kit.avatar >= setup.mode.avatarCount ||
                            !avatars.insert(kit.avatar).second)
                        {
                            return "流派编号或角色绑定无效 " + kit.name;
                        }
                    }
                }
            }
        }
        else
        {
            check(
                doc,
                {"schemaVersion", "maxHealth", "energy", "handSize", "entries", "deck", "floors"});
        }
        setup.cards = catalog.cards();
        setup.energy = stat(doc.at("energy"));
        setup.handSize = stat(doc.at("handSize"), 1, 10);
        setup.maxHealth = stat(doc.at("maxHealth"));
        setup.entries = links(doc.at("entries"));
        setup.deck = readCards(doc.at("deck"), catalog, false);
        const auto& floors = list(doc.at("floors"), 2, 5);
        for (std::size_t i = 0; i < floors.size(); ++i)
        {
            if (generated)
            {
                setup.stage.floors.emplace_back();
            }
            for (const auto& item : list(floors.at(i), 1, 2))
            {
                auto node = readNode(item, generated, catalog, schema == 3);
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
                if (generated)
                {
                    setup.stage.floors.back().push_back(node.id);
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

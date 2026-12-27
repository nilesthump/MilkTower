#include "CardFile.hpp"

#include "milk/content/RuleCatalog.hpp"

#include "milk/core/BattleTypes.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace milk::content
{
namespace
{
using namespace milk::battle;
using Json = nlohmann::json;
using References = std::map<std::string, std::size_t>;
constexpr std::size_t kMaxFileBytes = 1024 * 1024;
constexpr int kMaxDepth = 12;
constexpr std::size_t kMaxSteps = 64;
constexpr int kMaxHits = 64;
constexpr int kMaxWaves = 256;

// 严格读取当前对象。不能让拼错的可选字段静默退回默认值。
struct Object
{
    const Json& value;
    const std::filesystem::path& file;
    std::string path;

    [[noreturn]] void fail(std::string_view key, const std::string& message) const
    {
        throw LoadError{file, key.empty() ? path : path + "." + std::string(key), message};
    }

    void check(std::initializer_list<std::string_view> allowed) const
    {
        if (!value.is_object())
        {
            fail("", "需要 JSON 对象");
        }
        for (auto it = value.begin(); it != value.end(); ++it)
        {
            if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end())
            {
                fail(it.key(), "未知字段");
            }
        }
    }

    const Json& field(std::string_view key) const
    {
        const auto it = value.find(key);
        if (it == value.end())
        {
            fail(key, "缺少必填字段");
        }
        return *it;
    }

    const Json& array(std::string_view key, std::size_t limit) const
    {
        const auto& items = field(key);
        if (!items.is_array() || items.empty() || items.size() > limit)
        {
            fail(key, "需要长度为 1 到 " + std::to_string(limit) + " 的数组");
        }
        return items;
    }

    std::string text(std::string_view key) const
    {
        const auto& item = field(key);
        if (!item.is_string())
        {
            fail(key, "需要字符串");
        }
        const auto& s = item.get_ref<const std::string&>();
        if (s.size() > 128 || s.find_first_not_of(' ') == std::string::npos ||
            std::ranges::any_of(s,
                                [](unsigned char ch)
                                {
                                    return ch < 32 || ch == 127;
                                }))
        {
            fail(key, "需要非空文本，最多 128 字节，不含控制字符");
        }
        return s;
    }

    // JSON 正整数可能占满 uint64，先比较再收窄，禁止浮点或布尔隐式转换。
    std::int64_t number(std::string_view key, std::int64_t low, std::int64_t high) const
    {
        const auto& item = field(key);
        if (item.is_number_integer() &&
            (!item.is_number_unsigned() ||
             item.get<std::uint64_t>() <= static_cast<std::uint64_t>(high)))
        {
            const auto n = item.get<std::int64_t>();
            if (n >= low && n <= high)
            {
                return n;
            }
        }
        fail(key, "需要 " + std::to_string(low) + " 到 " + std::to_string(high) + " 之间的整数");
    }

    int integer(std::string_view key, int low = 1, int high = std::numeric_limits<int>::max()) const
    {
        return static_cast<int>(number(key, low, high));
    }
};

Attack attackStep(const Object& step)
{
    step.check({"type", "id", "amount", "hits", "target"});
    Attack attack{step.integer("amount", 0)};
    if (step.value.contains("hits"))
    {
        attack.hits = step.integer("hits", 1, kMaxHits);
    }
    if (step.value.contains("target"))
    {
        const auto target = step.text("target");
        if (target == "allEnemies")
        {
            attack.target = Target::AllEnemies;
        }
        else if (target != "selected")
        {
            step.fail("target", "仅支持 selected 或 allEnemies");
        }
    }
    return attack;
}

Step compileStep(const Object& step, const References& refs, const std::vector<Step>& previous)
{
    const auto type = step.text("type");
    if (type == "attack")
    {
        return attackStep(step);
    }
    if (type == "draw" || type == "shield")
    {
        step.check({"type", "id", "count"});
        const int count = step.integer("count");
        return type == "draw" ? Step{Draw{count}} : Step{Shield{count}};
    }
    if (type == "heal")
    {
        step.check({"type", "id", "amount"});
        return Heal{step.integer("amount")};
    }
    if (type == "gainEnergy")
    {
        step.check({"type", "id", "amount", "team"});
        if (step.value.contains("team") && !step.field("team").is_boolean())
        {
            step.fail("team", "需要布尔值");
        }
        return GainEnergy{step.integer("amount"), step.value.value("team", false)};
    }
    if (type == "drain" || type == "killReward")
    {
        const auto from = step.text("from");
        const auto it = refs.find(from);
        if (it == refs.end() || !std::holds_alternative<Attack>(previous[it->second]))
        {
            step.fail("from", "只能引用本牌已声明的攻击步骤，未找到 " + from);
        }
        if (type == "drain")
        {
            step.check({"type", "id", "from"});
            return Drain{it->second};
        }
        step.check({"type", "id", "from", "amount"});
        return KillReward{it->second, step.integer("amount")};
    }
    step.fail("type", "未知效果 " + type);
}

NamedCard compileCard(Object card)
{
    card.check({"id", "name", "cost", "priority", "exhaust", "steps"});
    const auto id =
        static_cast<std::uint32_t>(card.number("id", 1, std::numeric_limits<std::uint32_t>::max()));
    card.path += "(id=" + std::to_string(id) + ")";
    CardDefinition definition{DefinitionId{id}, card.integer("cost", 0), {}};
    if (card.value.contains("priority"))
    {
        definition.priority = card.integer("priority", std::numeric_limits<int>::min());
    }
    if (card.value.contains("exhaust") && !card.field("exhaust").is_boolean())
    {
        card.fail("exhaust", "需要布尔值");
    }
    definition.exhaust = card.value.value("exhaust", false);
    const auto& steps = card.array("steps", kMaxSteps);
    References refs;
    int waves = 0;
    for (std::size_t index = 0; index < steps.size(); ++index)
    {
        const Object step{steps[index],
                          card.file,
                          card.path + ".steps[" + std::to_string(index) + "]"};
        auto effect = compileStep(step, refs, definition.steps);
        if (const auto* attack = std::get_if<Attack>(&effect))
        {
            waves += attack->hits;
            if (waves > kMaxWaves)
            {
                step.fail("hits", "整张牌的攻击段数超过 " + std::to_string(kMaxWaves));
            }
        }
        if (step.value.contains("id") && !refs.emplace(step.text("id"), index).second)
        {
            step.fail("id", "同一张牌内步骤标识重复");
        }
        definition.steps.push_back(std::move(effect));
    }
    return {std::move(definition), card.text("name")};
}

Json parse(const std::filesystem::path& file, const std::string& bytes)
{
    // 默认 DOM 遇到同名键会覆盖前值，因此在建树期间检查，包含转义后相同的键。
    std::vector<std::set<std::string>> objects;
    const auto validate = [&](int depth, Json::parse_event_t event, Json& parsed)
    {
        using EventType = Json::parse_event_t;
        if (depth > kMaxDepth)
        {
            throw LoadError{file, "$", "JSON 嵌套过深"};
        }
        if (event == EventType::object_start)
        {
            objects.emplace_back();
        }
        else if (event == EventType::object_end)
        {
            objects.pop_back();
        }
        else if (event == EventType::key &&
                 !objects.back().insert(parsed.get<std::string>()).second)
        {
            throw LoadError{file, "$", "重复 JSON 字段 " + parsed.dump()};
        }
        return true;
    };
    if (bytes.find('\0') != std::string::npos)
    {
        throw LoadError{file, "$", "文件含非法空字节"};
    }
    try
    {
        return Json::parse(bytes, validate);
    }
    catch (const Json::exception& error)
    {
        throw LoadError{file, "$", error.what()};
    }
}
} // namespace

std::vector<NamedCard> readCardFile(const std::filesystem::path& file, std::size_t& remainingBytes)
{
    const auto size = std::filesystem::file_size(file);
    if (size > kMaxFileBytes || size > remainingBytes)
    {
        throw LoadError{file, "$", "单文件或整个目录超过读取上限"};
    }
    remainingBytes -= static_cast<std::size_t>(size);
    std::ifstream input(file, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(size)) ||
        input.peek() != std::char_traits<char>::eof() || input.bad())
    {
        throw LoadError{file, "$", "文件无法完整读取或读取期间发生变化"};
    }
    const Json document = parse(file, bytes);
    const Object root{document, file, "$"};
    root.check({"schemaVersion", "cards"});
    static_cast<void>(root.integer("schemaVersion", 1, 1));
    const auto& cards = root.array("cards", 1024);
    std::vector<NamedCard> loaded;
    for (std::size_t index = 0; index < cards.size(); ++index)
    {
        loaded.push_back(
            compileCard({cards[index], file, "$.cards[" + std::to_string(index) + "]"}));
    }
    return loaded;
}
} // namespace milk::content

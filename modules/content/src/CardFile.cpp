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

template <typename Enum>
Enum choice(const Object& object,
            std::string_view key,
            Enum fallback,
            std::initializer_list<std::pair<std::string_view, Enum>> values)
{
    if (!object.value.contains(key))
    {
        return fallback;
    }
    const auto text = object.text(key);
    for (const auto& [name, value] : values)
    {
        if (name == text)
        {
            return value;
        }
    }
    object.fail(key, "未知枚举值 " + text);
}

Attack attackStep(const Object& step)
{
    step.check(
        {"type", "id", "phase", "when", "amount", "hits", "target", "source", "batch", "order"});
    Attack attack{step.integer("amount", 0)};
    if (step.value.contains("hits"))
    {
        attack.hits = step.integer("hits", 1, kMaxHits);
    }
    attack.target = choice(step,
                           "target",
                           Target::Selected,
                           {{"selected", Target::Selected},
                            {"allEnemies", Target::AllEnemies},
                            {"randomEnemy", Target::RandomEnemy}});
    attack.batch = choice(step,
                          "batch",
                          BatchMode::PerWave,
                          {{"perWave", BatchMode::PerWave},
                           {"perTarget", BatchMode::PerTarget},
                           {"combined", BatchMode::Combined}});
    attack.source = choice(step,
                           "source",
                           SourcePolicy::RequireAlive,
                           {{"requireAlive", SourcePolicy::RequireAlive},
                            {"requireDead", SourcePolicy::RequireDead},
                            {"persistAfterDeath", SourcePolicy::PersistAfterDeath}});
    if (step.value.contains("order"))
    {
        std::set<EnemyId> seen;
        for (const auto& entry : step.array("order", 64))
        {
            if (!entry.is_number_unsigned() || entry.get<std::uint64_t>() == 0 ||
                entry.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
            {
                step.fail("order", "敌人实例 ID 必须为正 32 位整数");
            }
            const auto id = EnemyId{entry.get<std::uint32_t>()};
            if (!seen.insert(id).second)
            {
                step.fail("order", "敌人实例 ID 重复");
            }
            attack.order.push_back(id);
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
        step.check({"type", "id", "phase", "when", "count"});
        const int count = step.integer("count");
        return type == "draw" ? Step{Draw{count}} : Step{Shield{count}};
    }
    if (type == "heal")
    {
        step.check({"type", "id", "phase", "when", "amount"});
        return Heal{step.integer("amount")};
    }
    if (type == "gainEnergy")
    {
        step.check({"type", "id", "phase", "when", "amount", "team"});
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
            step.check({"type", "id", "phase", "when", "from"});
            return Drain{it->second};
        }
        step.check({"type", "id", "phase", "when", "from", "amount"});
        return KillReward{it->second, step.integer("amount")};
    }
    step.fail("type", "未知效果 " + type);
}

StepRule compileRule(const Object& step, const References& refs, const std::vector<Step>& previous)
{
    StepRule rule;
    rule.timing = choice(step,
                         "phase",
                         StepTiming::Auto,
                         {{"auto", StepTiming::Auto},
                          {"immediate", StepTiming::Immediate},
                          {"delayed", StepTiming::Delayed}});
    if (!step.value.contains("when"))
    {
        return rule;
    }
    const Object when{step.field("when"), step.file, step.path + ".when"};
    when.check({"type", "from"});
    static_cast<void>(when.field("type"));
    rule.condition = choice(when,
                            "type",
                            Condition::Always,
                            {{"wounded", Condition::Wounded},
                             {"shielded", Condition::Shielded},
                             {"applied", Condition::Applied},
                             {"damaged", Condition::Damaged},
                             {"killed", Condition::Killed},
                             {"targetLost", Condition::TargetLost},
                             {"drawn", Condition::Drawn},
                             {"restored", Condition::Restored}});
    if (rule.condition == Condition::Wounded || rule.condition == Condition::Shielded)
    {
        when.check({"type"});
        return rule;
    }
    const auto from = when.text("from");
    const auto it = refs.find(from);
    if (it == refs.end())
    {
        when.fail("from", "条件只能引用当前作用域内前面的步骤");
    }
    rule.from = it->second;
    const auto& value = previous[rule.from];
    const auto type = rule.condition;
    if (type == Condition::Applied ||
        (type == Condition::Drawn && std::holds_alternative<Draw>(value)) ||
        (type == Condition::Restored &&
         (std::holds_alternative<Heal>(value) || std::holds_alternative<Drain>(value))) ||
        ((type == Condition::Damaged || type == Condition::Killed ||
          type == Condition::TargetLost) &&
         std::holds_alternative<Attack>(value)))
    {
        return rule;
    }
    when.fail("from", "条件与引用步骤的结果类型不匹配");
}

struct Compiler
{
    CardDefinition& card;
    int waves = 0;
    bool delayed = false;

    // 每次展开复制可见名字。循环体可读取外层结果，不能把某次迭代的名字泄漏到外层。
    void expand(const Object& owner, References refs, int depth)
    {
        if (depth > 3)
        {
            owner.fail("steps", "重复嵌套不能超过三层");
        }
        const auto& list = owner.array("steps", kMaxSteps);
        for (std::size_t i = 0; i < list.size(); ++i)
        {
            const Object step{list[i],
                              owner.file,
                              owner.path + ".steps[" + std::to_string(i) + "]"};
            if (step.text("type") == "repeat")
            {
                step.check({"type", "count", "steps"});
                const int count = step.integer("count", 1, 16);
                for (int n = 0; n < count; ++n)
                {
                    expand(step, refs, depth + 1);
                }
                continue;
            }
            if (card.steps.size() >= kMaxSteps)
            {
                step.fail("", "展开后步骤超过上限");
            }
            auto effect = compileStep(step, refs, card.steps);
            const auto rule = compileRule(step, refs, card.steps);
            if (const auto* attack = std::get_if<Attack>(&effect))
            {
                waves += attack->hits;
                delayed = true;
                if (waves > kMaxWaves)
                {
                    step.fail("hits", "整张牌的攻击段数超过 " + std::to_string(kMaxWaves));
                }
            }
            if (rule.timing == StepTiming::Immediate && delayed)
            {
                step.fail("phase", "攻击和已进入延迟段的后续步骤不能标为即时");
            }
            delayed |= rule.timing == StepTiming::Delayed;
            if (step.value.contains("id") &&
                !refs.emplace(step.text("id"), card.steps.size()).second)
            {
                step.fail("id", "同一作用域内步骤标识重复");
            }
            card.steps.push_back(std::move(effect));
            card.rules.push_back(rule);
        }
    }
};

NamedCard compileCard(Object card)
{
    card.check({"id", "name", "cost", "priority", "exhaust", "steps", "kind", "targetLoss"});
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
    definition.kind = choice(card,
                             "kind",
                             ActionKind::Card,
                             {{"card", ActionKind::Card},
                              {"potion", ActionKind::Potion},
                              {"skill", ActionKind::Skill},
                              {"relic", ActionKind::Relic}});
    definition.targetLoss = choice(card,
                                   "targetLoss",
                                   TargetLoss::Refund,
                                   {{"refund", TargetLoss::Refund},
                                    {"consume", TargetLoss::Consume},
                                    {"retarget", TargetLoss::Retarget}});
    Compiler{definition}.expand(card, {}, 0);
    // 旧文件仍编译到相同的默认表示，避免空规则与显式默认值影响摘要。
    if (std::ranges::all_of(definition.rules,
                            [](const auto& rule)
                            {
                                return rule == StepRule{};
                            }))
    {
        definition.rules.clear();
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

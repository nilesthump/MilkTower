#include "Play.hpp"

#include "milk/content/RuleCatalog.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <istream>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>

namespace milk::headless
{
namespace
{
using namespace milk::battle;
using content::RuleCatalog;

BattleSetup encounter(const RuleCatalog& catalog)
{
    Character hero{CharacterId{1}};
    hero.body.health = 14;
    hero.energy = 3;
    hero.energyPerTurn = 3;
    // 新定义进起手，后两组留给抽牌。相同定义的三份牌使用不同实例。
    std::uint32_t nextId = 1;
    for (int copy = 0; copy < 3; ++copy)
    {
        auto& pile = copy == 0 ? hero.hand : hero.drawPile;
        for (const auto& card : catalog.cards())
        {
            pile.push_back({CardId{nextId++}, card.id});
        }
    }
    return {catalog.cards(),
            {hero},
            {{EnemyId{1}, Fighter{10, 10}, 2}, {EnemyId{2}, Fighter{16, 16}, 3}}};
}

struct Describe
{
    std::ostream& out;

    void operator()(const Attack& effect) const
    {
        out << (effect.target == Target::Selected      ? "单体"
                : effect.target == Target::RandomEnemy ? "随机"
                                                       : "全体")
            << effect.amount << "伤害";
        if (effect.hits > 1)
        {
            out << "×" << effect.hits;
        }
    }
    void operator()(Draw effect) const
    {
        out << "抽" << effect.count << "张";
    }
    void operator()(Heal effect) const
    {
        out << "回复" << effect.amount << "生命";
    }
    void operator()(Shield effect) const
    {
        out << "护盾" << effect.count << "次";
    }
    void operator()(GainEnergy effect) const
    {
        out << (effect.isTeam ? "全队" : "") << "回" << effect.amount << "费";
    }
    void operator()(Drain effect) const
    {
        out << "按第" << effect.attackIndex + 1 << "步吸血";
    }
    void operator()(KillReward effect) const
    {
        out << "第" << effect.attackIndex + 1 << "步击杀回" << effect.amount << "费";
    }
};

void showBoard(const BattleState& state, std::ostream& out)
{
    const Character& hero = state.characters.front();
    out << "\n回合 " << state.turn << "  生命 " << hero.body.health << '/' << hero.body.maxHealth
        << "  费用 " << hero.energy << "  护盾 " << hero.body.shields << "  牌库 "
        << hero.drawPile.size() << '\n';
    for (std::size_t index = 0; index < state.enemies.size(); ++index)
    {
        const Enemy& enemy = state.enemies[index];
        out << "敌人 " << index + 1 << "  生命 " << enemy.body.health;
        if (state.outcome == Outcome::Ongoing && enemy.body.health > 0)
        {
            out << "  将攻击 " << enemy.attack << " 点";
        }
        out << '\n';
    }
}

void prompt(const RuleCatalog& catalog, const BattleState& state, std::ostream& out)
{
    const auto& hero = state.characters.front();
    if (state.phase == Phase::Grace)
    {
        out << (hero.hasEnded ? "输入 undo 撤销结束，或 confirm 确认结束"
                              : "无可用牌，输入 confirm 结束回合");
    }
    else
    {
        for (std::size_t index = 0; index < hero.hand.size(); ++index)
        {
            const DefinitionId id = hero.hand[index].definition;
            const auto& card = *catalog.find(id);
            out << '[' << index + 1 << "] " << catalog.name(id) << "  " << card.cost << "费";
            for (const auto& step : card.steps)
            {
                out << "  ";
                std::visit(Describe{out}, step);
            }
            out << '\n';
        }
        out << "输入手牌序号，可另加敌人序号（如 1 2）。省略时默认首个活目标。end 结束回合";
    }
    out << "，quit 退出\n> " << std::flush;
}

std::optional<std::size_t> position(std::string_view text, std::size_t size)
{
    std::size_t value = 0;
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value == 0 || value > size)
    {
        return std::nullopt;
    }
    return value - 1;
}

std::optional<Command> parse(const RuleCatalog& catalog,
                             const BattleState& state,
                             const std::string& choice,
                             const std::string& target)
{
    const Character& hero = state.characters.front();
    if (state.phase == Phase::Grace)
    {
        if (target.empty() && choice == "confirm")
        {
            return Expire{state.window};
        }
        if (target.empty() && choice == "undo" && hero.hasEnded)
        {
            return UndoEnd{hero.id};
        }
        return std::nullopt;
    }
    if (target.empty() && choice == "end")
    {
        return EndTurn{hero.id};
    }
    const auto index = position(choice, hero.hand.size());
    if (!index)
    {
        return std::nullopt;
    }
    const auto& card = hero.hand[*index];
    Play playCard{hero.id, card.id};
    if (!target.empty())
    {
        const auto enemy = position(target, state.enemies.size());
        if (!enemy)
        {
            return std::nullopt;
        }
        playCard.target = state.enemies[*enemy].id;
    }
    else if (catalog.requiresTarget(card.definition))
    {
        const auto enemy = std::ranges::find_if(state.enemies,
                                                [](const Enemy& unit)
                                                {
                                                    return unit.body.health > 0;
                                                });
        if (enemy != state.enemies.end())
        {
            playCard.target = enemy->id;
        }
    }
    return playCard;
}

bool report(const Update& update, std::ostream& out)
{
    if (update.error == Error::InsufficientEnergy)
    {
        out << "费用不足。\n";
        return true;
    }
    if (update.error == Error::InvalidTarget)
    {
        out << "目标无效。单体牌只能选存活敌人，其他牌无需指定目标。\n";
        return true;
    }
    if (update.error != Error::None)
    {
        out << "战斗结算失败，错误码 " << static_cast<int>(update.error) << '\n';
        return false;
    }
    for (const auto& event : update.events)
    {
        if (const auto* hit = std::get_if<Hit>(&event))
        {
            if (const auto* enemy = std::get_if<EnemyId>(&hit->target))
            {
                out << "敌人 " << static_cast<std::uint32_t>(*enemy);
            }
            else
            {
                out << "你";
            }
            out << " 失去 " << hit->healthLoss << " 生命"
                << (hit->shieldSpent ? "（消耗护盾）" : "") << '\n';
        }
        else if (const auto* step = std::get_if<StepFinished>(&event))
        {
            if (step->result.healthRestored > 0)
            {
                out << "回复 " << step->result.healthRestored << " 生命\n";
            }
            if (!step->result.drawnCards.empty())
            {
                out << "抽到 " << step->result.drawnCards.size() << " 张牌\n";
            }
        }
    }
    return true;
}

bool submit(Battle& battle,
            const RuleCatalog& catalog,
            const Command& command,
            std::ostream& output)
{
    std::string_view cardName;
    if (const auto* playCard = std::get_if<Play>(&command))
    {
        const auto& hand = battle.state().characters.front().hand;
        const auto card = std::ranges::find(hand, playCard->card, &BattleCard::id);
        cardName = catalog.name(card->definition);
    }
    const auto update = battle.submit(command);
    if (update.accepted && !cardName.empty())
    {
        output << "打出「" << cardName << "」\n";
    }
    return report(update, output);
}
} // namespace

int play(const content::RuleCatalog& catalog, std::istream& input, std::ostream& output)
{
    auto created = Battle::create(encounter(catalog));
    auto* battle = std::get_if<Battle>(&created);
    if (!battle)
    {
        output << "无法创建战斗。\n";
        return EXIT_FAILURE;
    }
    while (battle->state().outcome == Outcome::Ongoing)
    {
        const auto& state = battle->state();
        if (state.phase == Phase::EnemyTurn)
        {
            output << "敌方行动\n";
            const auto update = battle->submit(AdvanceEnemy{});
            if (!report(update, output) || !update.accepted)
            {
                return EXIT_FAILURE;
            }
            continue;
        }
        showBoard(state, output);
        prompt(catalog, state, output);
        std::string line;
        if (!std::getline(input, line))
        {
            return input.eof() ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        std::istringstream fields(line);
        std::string choice;
        std::string target;
        std::string extra;
        fields >> choice >> target;
        if (choice == "quit" && target.empty())
        {
            return EXIT_SUCCESS;
        }
        const auto command = parse(catalog, state, choice, target);
        if (!command || fields >> extra)
        {
            output << "输入无效，请按提示重试。\n";
            continue;
        }
        if (!submit(*battle, catalog, *command, output))
        {
            return EXIT_FAILURE;
        }
    }
    showBoard(battle->state(), output);
    output << (battle->state().outcome == Outcome::Victory ? "战斗胜利！\n" : "战斗失败。\n");
    return EXIT_SUCCESS;
}
} // namespace milk::headless

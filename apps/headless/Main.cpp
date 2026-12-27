#include "Play.hpp"

#include "milk/content/RuleCatalog.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <system_error>
#include <variant>

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
using namespace milk::battle;
using milk::content::RuleCatalog;
namespace fs = std::filesystem;

constexpr CharacterId kFirst{1};
constexpr CharacterId kSecond{2};
constexpr EnemyId kOpponent{1};
constexpr DefinitionId kMulti{1};
constexpr DefinitionId kFinisher{2};
constexpr DefinitionId kTeam{3};

BattleSetup teamScenario(const RuleCatalog& catalog)
{
    Character first{kFirst};
    first.hand = {{CardId{1}, kMulti}, {CardId{2}, kFinisher}};
    Character second{kSecond};
    second.hand = {{CardId{3}, kTeam}, {CardId{4}, kFinisher}};
    Enemy enemy{kOpponent};
    enemy.body.defense = 1;
    return {catalog.cards(), {first, second}, {enemy}};
}

bool advance(Battle& battle, const Command& command)
{
    const Update update = battle.submit(command);
    if (update.error != Error::None)
    {
        std::cerr << "Command failed, error " << static_cast<int>(update.error) << '\n';
        return false;
    }
    for (const auto& event : update.events)
    {
        if (const auto* hit = std::get_if<Hit>(&event))
        {
            const bool toEnemy = std::holds_alternative<EnemyId>(hit->target);
            std::cout << (toEnemy ? "  enemy" : "  hero") << " lost " << hit->healthLoss << " HP\n";
        }
    }
    const auto& state = battle.state();
    std::cout << "Turn " << state.turn << " / round " << state.round << " | enemy HP "
              << state.enemies[0].body.health << " | energy";
    for (const Character& actor : state.characters)
    {
        std::cout << " " << actor.energy;
    }
    std::cout << '\n';
    return true;
}

bool soloBattle(const RuleCatalog& catalog)
{
    std::cout << "Solo | two turns\n";
    Character hero{kFirst};
    hero.hand = {{CardId{1}, kFinisher}};
    hero.drawPile = {{CardId{2}, kFinisher}};
    auto result = Battle::create({catalog.cards(), {hero}, {Enemy{kOpponent}}});
    auto* battle = std::get_if<Battle>(&result);
    return battle && advance(*battle, Play{kFirst, CardId{1}, kOpponent}) &&
           advance(*battle, AdvanceEnemy{}) &&
           advance(*battle, Play{kFirst, CardId{2}, kOpponent}) &&
           battle->state().outcome == Outcome::Victory;
}

bool teamBattle(const RuleCatalog& catalog)
{
    std::cout << "Two characters | same turn\n";
    auto result = Battle::create(teamScenario(catalog));
    auto* battle = std::get_if<Battle>(&result);
    // 先登记后手，双方费用同时耗尽；完成连击和回费后，同回合继续出牌。
    return battle && advance(*battle, Play{kSecond, CardId{3}, kOpponent}) &&
           advance(*battle, Play{kFirst, CardId{1}, kOpponent}) && battle->canAct(kFirst) &&
           battle->canAct(kSecond) && advance(*battle, Play{kFirst, CardId{2}, kOpponent}) &&
           advance(*battle, Play{kSecond, CardId{4}, kOpponent}) &&
           battle->state().outcome == Outcome::Victory;
}
void printState(std::string_view label, const BattleState& state)
{
    const auto& hero = state.characters[0];
    std::cout << label << " hp=" << hero.body.health << " energy=" << hero.energy
              << " hand=" << hero.hand.size() << " shields=" << hero.body.shields
              << " ally=" << state.characters[1].energy
              << " enemies=" << state.enemies[0].body.health << ',' << state.enemies[1].body.health
              << '\n';
}

// 给任意定义一份手牌和两份可抽取的实例，用同伴的选择隔开即时段与延迟段。
bool tryCard(const RuleCatalog& catalog, std::string_view input)
{
    std::uint32_t number{};
    const auto parsed = std::from_chars(input.data(), input.data() + input.size(), number);
    const DefinitionId id{number};
    const auto* card = catalog.find(id);
    if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size() || !card)
    {
        std::cerr << "Unknown card " << input << '\n';
        return false;
    }
    Character first{kFirst, Fighter{8, 30}, (std::max)(3, card->cost)};
    first.hand = {{CardId{1}, id}};
    first.drawPile = {{CardId{2}, id}, {CardId{3}, id}};
    Character ally{kSecond};
    ally.energy = (std::max)(1, card->cost);
    ally.hand = {{CardId{4}, id}};
    auto result =
        Battle::create({catalog.cards(),
                        {first, ally},
                        {{kOpponent, Fighter{10, 10}}, {EnemyId{2}, Fighter{.defense = 1}}}});
    auto* battle = std::get_if<Battle>(&result);
    if (!battle)
    {
        return false;
    }
    Play play{kFirst, CardId{1}};
    if (catalog.requiresTarget(id))
    {
        play.target = kOpponent;
    }
    std::cout << number << " " << catalog.name(id) << '\n';
    const auto initial = battle->submit(play);
    if (initial.error != Error::None)
    {
        std::cerr << "Registration failed " << static_cast<int>(initial.error) << '\n';
        return false;
    }
    printState("before-resolution", battle->state());
    const auto resolved = battle->submit(Skip{kSecond});
    if (resolved.error != Error::None)
    {
        std::cerr << "Resolution failed " << static_cast<int>(resolved.error) << '\n';
        return false;
    }
    printState("after-resolution", battle->state());
    return true;
}

int run(int argc, char** argv)
{
    fs::path directory = "content/cards";
    int next = 1;
    if (argc >= 3 && std::string_view(argv[1]) == "--catalog")
    {
        directory = argv[2];
        next = 3;
    }
    else if (!fs::exists(directory))
    {
        directory = fs::path(argv[0]).parent_path() / directory;
    }
    const std::string_view mode = next < argc ? argv[next++] : "--demo";
    if (mode == "--help")
    {
        std::cout << "MilkHeadless [--catalog DIR] [--play | --list | --try ID | --demo]\n";
        return EXIT_SUCCESS;
    }
    milk::content::CatalogLoader loader;
    if (const auto error = loader.reload(directory))
    {
        std::cerr << error->file << " " << error->field << " " << error->message << '\n';
        return EXIT_FAILURE;
    }
    const auto catalog = loader.current();
    if (mode == "--try" && next + 1 == argc)
    {
        return tryCard(*catalog, argv[next]) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (next != argc)
    {
        return EXIT_FAILURE;
    }
    if (mode == "--play")
    {
        return milk::headless::play(*catalog, std::cin, std::cout);
    }
    if (mode == "--list")
    {
        std::cout << "cards=" << catalog->cards().size() << '\n';
        for (const auto& card : catalog->cards())
        {
            std::cout << static_cast<std::uint32_t>(card.id) << " " << catalog->name(card.id)
                      << " cost=" << card.cost << " steps=" << card.steps.size() << '\n';
        }
        return EXIT_SUCCESS;
    }
    if (mode == "--demo")
    {
        if (!soloBattle(*catalog) || !teamBattle(*catalog))
        {
            std::cerr << "Demo requires the original base.json cards 1, 2 and 3.\n";
            return EXIT_FAILURE;
        }
        std::cout << "Victory in both encounters\n";
        return EXIT_SUCCESS;
    }
    std::cerr << "Invalid options. See --help.\n";
    return EXIT_FAILURE;
}
} // namespace

int main(int argc, char** argv)
{
#ifdef _WIN32
    const auto previous = GetConsoleOutputCP();
    if (previous)
    {
        SetConsoleOutputCP(CP_UTF8);
    }
#endif
    const int result = run(argc, argv);
#ifdef _WIN32
    if (previous)
    {
        std::cout.flush();
        SetConsoleOutputCP(previous);
    }
#endif
    return result;
}

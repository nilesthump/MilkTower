#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <cstdlib>
#include <iostream>
#include <variant>

namespace
{
using namespace milk::battle;

constexpr CharacterId kFirst{1};
constexpr CharacterId kSecond{2};
constexpr EnemyId kOpponent{1};
constexpr DefinitionId kMulti{1};
constexpr DefinitionId kFinisher{2};
constexpr DefinitionId kTeam{3};

BattleSetup teamScenario()
{
    Character first{kFirst};
    first.hand = {{CardId{1}, kMulti}, {CardId{2}, kFinisher}};
    Character second{kSecond};
    second.hand = {{CardId{3}, kTeam}, {CardId{4}, kFinisher}};
    Enemy enemy{kOpponent};
    enemy.body.defense = 1;
    return {{{kMulti, 1, {Attack{2, 5}, GainEnergy{2}}},
             {kFinisher, 1, {Attack{10}}},
             {kTeam, 1, {Attack{3}, GainEnergy{1, true}}}},
            {first, second},
            {enemy}};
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

bool soloBattle()
{
    std::cout << "Solo | two turns\n";
    Character hero{kFirst};
    hero.hand = {{CardId{1}, kFinisher}};
    hero.drawPile = {{CardId{2}, kFinisher}};
    auto result = Battle::create({{{kFinisher, 1, {Attack{10}}}}, {hero}, {Enemy{kOpponent}}});
    auto* battle = std::get_if<Battle>(&result);
    return battle && advance(*battle, Play{kFirst, CardId{1}, kOpponent}) &&
           advance(*battle, AdvanceEnemy{}) &&
           advance(*battle, Play{kFirst, CardId{2}, kOpponent}) &&
           battle->state().outcome == Outcome::Victory;
}

bool teamBattle()
{
    std::cout << "Two characters | same turn\n";
    auto result = Battle::create(teamScenario());
    auto* battle = std::get_if<Battle>(&result);
    // 先登记后手，双方费用同时耗尽；完成连击和回费后，同回合继续出牌。
    return battle && advance(*battle, Play{kSecond, CardId{3}, kOpponent}) &&
           advance(*battle, Play{kFirst, CardId{1}, kOpponent}) && battle->canAct(kFirst) &&
           battle->canAct(kSecond) && advance(*battle, Play{kFirst, CardId{2}, kOpponent}) &&
           advance(*battle, Play{kSecond, CardId{4}, kOpponent}) &&
           battle->state().outcome == Outcome::Victory;
}
} // namespace

int main()
{
    if (!soloBattle() || !teamBattle())
    {
        return EXIT_FAILURE;
    }
    std::cout << "Victory in both encounters\n";
    return EXIT_SUCCESS;
}

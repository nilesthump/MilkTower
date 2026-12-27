#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/core/Random.hpp"
#include "milk/ports/Fields.hpp"
#include "milk/protocol/Frame.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <variant>
#include <vector>

namespace
{
using namespace milk::battle;
constexpr std::uint64_t kSeed = 0x0123456789abcdefULL;
constexpr CharacterId kFirst{1};
constexpr CharacterId kSecond{2};
constexpr EnemyId kTarget{3};
constexpr DefinitionId kBurst{1};
constexpr DefinitionId kDraw{2};

bool randomVector()
{
    std::uint64_t state = kSeed;
    if (milk::random::next(state) != 0x157a3807a48faa9dULL ||
        milk::random::next(state) != 0xd573529b34a1d093ULL)
    {
        return false;
    }
    std::vector<int> deck{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    milk::random::shuffle(deck, state);
    return deck == std::vector<int>{2, 1, 7, 3, 9, 8, 4, 0, 5, 6} && state == 0xcd85806001df22d6ULL;
}

bool binaryVector()
{
    // 逐字节核对小端领域值、Protobuf 变长整数和第 16 号 bytes 字段。
    const auto body = milk::ports::pack(kSeed, -2, true);
    const milk::protocol::Fields fields{2, 7, 300};
    const auto frame = milk::protocol::encode(fields, body);
    const std::string expected("\x08\x02\x10\x07\x18\xac\x02\x82\x01\x0d"
                               "\xef\xcd\xab\x89\x67\x45\x23\x01\xfe\xff\xff\xff\x01",
                               23);
    std::string payload;
    std::uint64_t seed = 0;
    int debt = 0;
    bool ready = false;
    return frame == expected && milk::protocol::decode(frame, payload) == fields &&
           milk::ports::unpack(payload, seed, debt, ready) && seed == kSeed && debt == -2 && ready;
}

bool replayVector()
{
    Character first{kFirst};
    first.hand = {{CardId{1}, kBurst}, {CardId{2}, kDraw}};
    Character second{kSecond};
    second.hand = {{CardId{3}, kDraw}};
    second.drawPile = {{CardId{4}, kBurst}};
    Enemy enemy{kTarget};
    enemy.body.defense = 1;
    enemy.body.shields = 1;
    const std::vector<CardDefinition> cards{{kBurst, 1, {Attack{2, 5}, GainEnergy{1, true}}},
                                            {kDraw, 1, {Draw{1}, Attack{10}}}};
    auto initial = Battle::create({cards, {first, second}, {enemy}});
    auto* battle = std::get_if<Battle>(&initial);
    if (!battle || !battle->submit(Play{kSecond, CardId{3}, kTarget}).accepted ||
        battle->state().pending.size() != 1 || battle->state().characters[1].hand.size() != 1)
    {
        return false;
    }
    auto restored = Battle::restore(cards, battle->state());
    auto* copy = std::get_if<Battle>(&restored);
    if (!copy)
    {
        return false;
    }

    // 后手先登记并抽牌，恢复后不能重复抽取。按战位执行先手的五连击及回费，再执行后手单击。
    constexpr Play finish{kFirst, CardId{1}, kTarget};
    const auto actual = battle->submit(finish);
    const auto replay = copy->submit(finish);
    std::vector<int> losses;
    for (const auto& event : actual.events)
    {
        if (const auto* hit = std::get_if<Hit>(&event))
        {
            losses.push_back(hit->healthLoss);
        }
    }
    const auto& state = battle->state();
    return actual.error == Error::None && replay.error == Error::None &&
           actual.events == replay.events && state == copy->state() &&
           losses == std::vector<int>{0, 1, 1, 1, 1, 9} && state.enemies[0].body.health == 7 &&
           state.characters[0].energy == 1 && state.characters[1].energy == 1 && state.turn == 1;
}

bool damageProperties()
{
    std::uint64_t state = kSeed;
    auto sample = [&](unsigned range)
    {
        return static_cast<int>(milk::random::next(state) % range);
    };
    for (int index = 0; index < 256; ++index)
    {
        Character actor{kFirst};
        actor.hand = {{CardId{1}, kBurst}};
        Enemy enemy{kTarget};
        enemy.body.defense = sample(4);
        enemy.body.shields = sample(4);
        enemy.body.block = sample(6);
        const int amount = 1 + sample(6);
        const int hits = 1 + sample(3);
        auto initial = Battle::create({{{kBurst, 1, {Attack{amount, hits}}}}, {actor}, {enemy}});
        auto* battle = std::get_if<Battle>(&initial);
        if (!battle)
        {
            return false;
        }
        const auto before = battle->state();
        const auto rejected = battle->submit(Play{kFirst, CardId{1}, EnemyId{99}});
        if (rejected.error != Error::InvalidTarget || battle->state() != before)
        {
            return false;
        }
        const auto result = battle->submit(Play{kFirst, CardId{1}, kTarget});
        const int active = amount > enemy.body.defense ? hits : 0;
        const int blocked = std::min(active, enemy.body.shields);
        const int incoming = (active - blocked) * (amount - enemy.body.defense);
        const auto& after = battle->state().enemies.front().body;
        if (result.error != Error::None || after.shields != enemy.body.shields - blocked ||
            after.block != std::max(0, enemy.body.block - incoming) ||
            after.health != enemy.body.health - std::max(0, incoming - enemy.body.block))
        {
            std::fprintf(stderr, "seed=0x0123456789abcdef sample=%d\n", index);
            return false;
        }
    }
    return true;
}
} // namespace

int main()
{
    struct Vector
    {
        const char* name;
        bool (*run)();
    };
    constexpr std::array vectors{Vector{"shuffle", randomVector},
                                 Vector{"wire", binaryVector},
                                 Vector{"pending-round", replayVector},
                                 Vector{"damage-256", damageProperties}};
    for (const auto& check : vectors)
    {
        if (!check.run())
        {
            std::fprintf(stderr, "FAIL %s\n", check.name);
            return 1;
        }
        std::printf("OK %s\n", check.name);
    }
    return 0;
}

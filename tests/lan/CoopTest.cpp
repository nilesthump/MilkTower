#include "TowerFile.hpp"
#include "milk/network/Channel.hpp"
#include "milk/viewmodel/Game.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace milk::viewmodel
{
namespace
{
using application::RoomPhase;
using application::RunPhase;

void press(Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    const auto frame = game.screen();
    for (auto it = frame.buttons.rbegin(); it != frame.buttons.rend(); ++it)
    {
        if (it->action == action && (!id || it->id == *id))
        {
            const auto r = it->rect;
            game.tap(r.x + r.w / 2, r.y + r.h / 2);
            return;
        }
    }
    throw std::runtime_error("按钮不可用 " + std::to_string(static_cast<int>(action)));
}

class Coop : public testing::Test
{
protected:
    void SetUp() override
    {
        const std::filesystem::path root{MILK_CONTENT_DIR};
        content::CatalogLoader loader;
        ASSERT_FALSE(loader.reload(root / "cards"));
        const auto catalog = loader.current();
        mSetup = std::get<application::RunSetup>(game::loadTower(root / "tower.json", *catalog));
        mSetup.deck.assign(10, battle::DefinitionId{2});
        for (const auto& card : catalog->cards())
        {
            mNames.emplace(card.id, catalog->name(card.id));
        }
    }
    void connect(Game& host, Game& guest)
    {
        press(host, Action::Lan);
        press(host, Action::Host);
        press(guest, Action::Lan);
        press(guest, Action::ChooseHero, 2);
        press(guest, Action::Search);
        for (const char digit : std::string_view("127.0.0.1"))
        {
            press(guest, Action::Keypad, std::string_view("123456789.0").find(digit));
        }
        press(guest, Action::Connect);
    }
    void pump(Game& host, Game& guest, const auto& done)
    {
        using namespace std::chrono_literals;
        auto end = std::chrono::steady_clock::now() + 3s;
        while (!done())
        {
            Screen before;
            host.tick(true, before);
            guest.tick(true, before);
            if (std::chrono::steady_clock::now() >= end)
            {
                throw std::runtime_error("同步超时 " + host.room().notice() + " / " +
                                         guest.room().notice());
            }
            std::this_thread::sleep_for(1ms);
        }
    }
    void sync(Game& host, Game& guest)
    {
        pump(host,
             guest,
             [&]
             {
                 return !guest.room().waiting() &&
                        runChecksum(host.run()) == runChecksum(guest.run()) &&
                        host.room().confirmed(0) == guest.room().confirmed(0) &&
                        host.room().confirmed(1) == guest.room().confirmed(1);
             });
        if (host.run().battleState())
        {
            ASSERT_TRUE(guest.run().battleState());
            EXPECT_EQ(*guest.run().battleState(), *host.run().battleState());
        }
    }
    void start(Game& host, Game& guest)
    {
        connect(host, guest);
        pump(host,
             guest,
             [&]
             {
                 return guest.room().phase() == RoomPhase::Lobby;
             });
        press(guest, Action::Ready);
        pump(host,
             guest,
             [&]
             {
                 return host.room().readyToStart();
             });
        press(host, Action::Begin);
        pump(host,
             guest,
             [&]
             {
                 return guest.room().phase() == RoomPhase::Active;
             });
        sync(host, guest);
        EXPECT_EQ(host.room().avatars(), guest.room().avatars());
        EXPECT_EQ(host.room().avatars()[1], 2u);
    }
    application::RunSetup mSetup;
    Names mNames;
};

TEST_F(Coop, SimultaneousSelectionAcrossFourFloors)
{
    for (auto& node : mSetup.nodes)
    {
        for (auto& enemy : node.enemies)
        {
            enemy.body.health = enemy.body.maxHealth = 5;
            enemy.body.defense = 0;
        }
    }
    Game host(mSetup, mNames, network::makeChannel());
    Game guest(mSetup, mNames, network::makeChannel());
    start(host, guest);
    for (const auto node : {11u, 21u, 31u, 41u})
    {
        press(host, Action::Route, node);
        sync(host, guest);
        if (node == 21)
        {
            continue;
        }
        ASSERT_EQ(host.run().state().phase, RunPhase::Battle);
        const auto& enemies = host.run().battleState()->enemies;
        press(guest, Action::Select);
        press(guest, Action::Target, static_cast<unsigned>(enemies.back().id));
        ASSERT_TRUE(guest.room().waiting());
        Screen before;
        host.tick(false, before);
        press(host, Action::Select);
        press(host, Action::Target, static_cast<unsigned>(enemies.front().id));
        ASSERT_EQ(host.run().battleState()->pending.size(), 1u);
        EXPECT_EQ(host.run().battleState()->characters[0].energy, 2);
        sync(host, guest);
        EXPECT_FALSE(host.takePlayback().empty());
        EXPECT_FALSE(guest.takePlayback().empty());
        EXPECT_TRUE(guest.takePlayback().empty());
        if (node != 41)
        {
            ASSERT_EQ(host.run().state().phase, RunPhase::Reward);
            press(guest, Action::Skip);
            press(host, Action::Skip);
            sync(host, guest);
            ASSERT_EQ(guest.run().state().phase, RunPhase::Map);
        }
    }
    EXPECT_EQ(host.run().state().phase, RunPhase::Victory);
    EXPECT_EQ(guest.run().state(1).path.size(), 4u);
}

TEST_F(Coop, UndoAndConfirmDoNotReplayTheEnemyTurn)
{
    Game host(mSetup, mNames, network::makeChannel());
    Game guest(mSetup, mNames, network::makeChannel());
    start(host, guest);
    press(host, Action::Route, 11);
    sync(host, guest);
    press(guest, Action::End);
    press(host, Action::End);
    sync(host, guest);
    ASSERT_EQ(guest.run().battleState()->phase, battle::Phase::Grace);
    press(host, Action::Confirm);
    sync(host, guest);
    press(guest, Action::Undo);
    sync(host, guest);
    EXPECT_FALSE(host.room().confirmed(0));
    EXPECT_EQ(host.run().battleState()->phase, battle::Phase::Choosing);
    press(guest, Action::End);
    sync(host, guest);
    press(guest, Action::Confirm);
    press(host, Action::Confirm);
    sync(host, guest);
    EXPECT_EQ(host.run().battleState()->turn, 2u);
    EXPECT_EQ(guest.run().battleState()->phase, battle::Phase::Choosing);
}

TEST_F(Coop, MismatchedRulesCannotStart)
{
    Game host(mSetup, mNames, network::makeChannel());
    ++mSetup.maxHealth;
    Game guest(mSetup, mNames, network::makeChannel());
    connect(host, guest);
    pump(host,
         guest,
         [&]
         {
             return host.room().phase() == RoomPhase::Lost;
         });
    EXPECT_EQ(host.run().seats(), 1u);
    EXPECT_FALSE(host.room().readyToStart());
}

TEST(Protocol, RejectsMalformedAndRepeatedFields)
{
    const auto c = network::makeChannel();
    ports::Packet p{ports::Message::Request, 9, 1, 2, 7, 0, 1, {ports::Choice::Play, 123456, 999}};
    const auto bytes = c.encode(p);
    EXPECT_EQ(c.decode(bytes), p);
    EXPECT_FALSE(c.decode(bytes + bytes));
    EXPECT_FALSE(c.decode(bytes.substr(0, bytes.size() - 1)));
    EXPECT_FALSE(c.decode(bytes + std::string("\x18") + std::string(10, '\xff')));
    p.seat = 2;
    EXPECT_FALSE(c.decode(c.encode(p)));
}
} // namespace
} // namespace milk::viewmodel

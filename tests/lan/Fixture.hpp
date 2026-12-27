#pragma once
#include "Package.hpp"
#include "TowerFile.hpp"
#include "milk/network/Channel.hpp"
#include "milk/storage/Store.hpp"
#include "milk/viewmodel/Game.hpp"

#include "milk/viewmodel/Client.hpp"
#include <array>
#include <deque>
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
        mSetup = std::get<application::RunSetup>(
            game::loadTower(root.parent_path() / "tests/lan/TowerV1.json", *catalog));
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
        pump(host,
             guest,
             [&]
             {
                 return host.room().local().port != 0;
             });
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

} // namespace
} // namespace milk::viewmodel

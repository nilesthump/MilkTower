#include "Fixture.hpp"

#include "milk/application/Archive.hpp"
#include "milk/application/Room.hpp"
#include "milk/ports/Fields.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace milk::viewmodel
{
namespace
{
namespace fs = std::filesystem;

class Expedition : public Coop
{
protected:
    void SetUp() override
    {
        // 使用客户端实际分发的规则包，跳过短对局夹具中的兼容地图和替换牌组。
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto dir = fs::temp_directory_path() / ("milk-expedition-" + std::to_string(stamp));
        ASSERT_TRUE(fs::create_directory(dir));
        mFolder = dir;
        mPackage = game::bundle(MILK_CONTENT_DIR);
        auto content = game::loadBundle(mPackage, mFolder / "rules");
        ASSERT_TRUE(content);
        mSetup = std::move(content->first);
        mNames = std::move(content->second);
    }

    ~Expedition() override
    {
        if (!mFolder.empty())
        {
            std::error_code ignored;
            fs::remove_all(mFolder, ignored);
        }
    }

    void settle(Game& host, Game& guest)
    {
        sync(host, guest);
        // 两端画面一致时，最后一份本地落盘回执可能仍在路上。
        pump(host,
             guest,
             [&]
             {
                 return !host.room().blocked() && !guest.room().blocked() &&
                        !host.room().waiting() && !guest.room().waiting() &&
                        host.room().revision() == guest.room().revision();
             });
        ASSERT_EQ(runChecksum(host.run()), runChecksum(guest.run()));
        (void)host.takePlayback();
        (void)guest.takePlayback();
    }

    void verifyCheckpoints(const Game& host, const Game& guest, std::size_t floor)
    {
        ASSERT_EQ(host.run().completed() + (host.run().state().phase == RunPhase::Victory ? 1 : 0),
                  floor);
        ASSERT_EQ(guest.run().state().path, host.run().state().path);
        std::string previous;
        for (const auto& name : kDatabases)
        {
            SCOPED_TRACE(name);
            storage::Store disk((mFolder / name).string());
            auto saved = disk.restore({}, ports::Level::L3).get();
            ASSERT_TRUE(saved.ok()) << saved.detail;
            const auto& checkpoint = saved.checkpoint;
            EXPECT_EQ(checkpoint.level, ports::Level::L3);
            EXPECT_EQ(checkpoint.revision, host.room().revision() + 1);
            ASSERT_EQ(checkpoint.packages.size(), 1U);
            EXPECT_TRUE(checkpoint.packages.front().data == mPackage);
            std::uint64_t checksum = 0;
            std::string encoded;
            ASSERT_TRUE(ports::unpack(checkpoint.payload, checksum, encoded));
            EXPECT_EQ(checksum, runChecksum(host.run()));
            application::Records records;
            ASSERT_TRUE(application::RunArchive::merge(records, encoded));
            auto restored = application::RunArchive::restore(mSetup, records);
            ASSERT_TRUE(restored);
            EXPECT_EQ(runChecksum(*restored), checksum);
            EXPECT_EQ(restored->state().path, host.run().state().path);
            if (!previous.empty())
            {
                EXPECT_TRUE(previous == checkpoint.payload);
            }
            previous = checkpoint.payload;
        }
    }

    static bool visible(Game& game, Action action)
    {
        const auto frame = game.screen();
        return std::ranges::find(frame.buttons, action, &Button::action) != frame.buttons.end();
    }

    void play(Game& game, std::size_t seat)
    {
        // 只按当前手牌与费用决定下一步，不预设抽牌顺序和实例编号。
        const auto& hero = game.run().battleState()->characters.at(seat);
        for (const auto& item : hero.hand)
        {
            const auto def =
                std::ranges::find(mSetup.cards, item.definition, &battle::CardDefinition::id);
            ASSERT_NE(def, mSetup.cards.end());
            if (def->cost > hero.energy)
            {
                continue;
            }
            const auto id = static_cast<std::uint32_t>(item.id);
            for (std::size_t i = 0; i < hero.hand.size(); ++i)
            {
                const auto frame = game.screen();
                ASSERT_FALSE(frame.hand.empty());
                if (frame.hand.back().id == id)
                {
                    press(game, Action::Select, id);
                    press(game, visible(game, Action::Use) ? Action::Use : Action::Target);
                    return;
                }
                press(game, Action::Next);
            }
            FAIL() << "转盘未找到实例 " << id;
        }
        press(game, Action::End);
    }

    void battleToCompletion(Game& host, Game& guest)
    {
        for (int input = 0; input < 200 && host.run().state().phase == RunPhase::Battle; ++input)
        {
            SCOPED_TRACE(input);
            const auto& state = *host.run().battleState();
            SCOPED_TRACE(state.turn);
            SCOPED_TRACE(state.round);
            if (visible(host, Action::Confirm))
            {
                press(host, Action::Confirm);
            }
            else if (visible(guest, Action::Confirm))
            {
                press(guest, Action::Confirm);
            }
            else if (visible(host, Action::Pass))
            {
                ASSERT_NO_FATAL_FAILURE(play(host, 0));
            }
            else
            {
                ASSERT_TRUE(visible(guest, Action::Pass));
                ASSERT_NO_FATAL_FAILURE(play(guest, 1));
            }
            ASSERT_NO_FATAL_FAILURE(settle(host, guest));
        }
        ASSERT_NE(host.run().state().phase, RunPhase::Battle);
        if (host.run().state().phase == RunPhase::Reward)
        {
            press(host, Action::Take);
            settle(host, guest);
            ASSERT_EQ(host.run().state().phase, RunPhase::Reward);
            press(guest, Action::Take);
            settle(host, guest);
        }
    }

    void agree(Game& host, Game& guest, std::uint32_t first, std::uint32_t second)
    {
        press(host, Action::Choose, first);
        settle(host, guest);
        press(guest, Action::Choose, second);
        settle(host, guest);
        press(host, Action::ConfirmOption);
        settle(host, guest);
        press(guest, Action::ConfirmOption);
        settle(host, guest);
    }

    void shop(Game& host, Game& guest)
    {
        if (host.run().floor() == 1)
        {
            const auto balance = guest.run().balance(1);
            const auto count = guest.run().state(1).inventory.bag.size();
            press(guest, Action::GearShop);
            press(guest, Action::SelectItem, 1);
            press(guest, Action::BuyGear);
            settle(host, guest);
            EXPECT_EQ(host.run().balance(1), balance - application::gear(1)->price);
            EXPECT_EQ(host.run().state(1).inventory.bag.size(), count + 1);
        }
        const auto before = host.run().state().deck.size();
        const auto gold = host.run().balance(0);
        press(host, Action::Refresh);
        settle(host, guest);
        const auto& shop = *guest.run().findNode(22);
        ASSERT_EQ(shop.refreshCount, 1U);
        EXPECT_EQ(guest.run().balance(0), gold - shop.refresh.price);
        for (const auto& item : shop.options)
        {
            if (item.card && item.price <= guest.run().balance(0))
            {
                const auto card = *item.card;
                agree(host, guest, item.id, 0);
                ASSERT_EQ(host.run().state().deck.size(), before + 1);
                EXPECT_EQ(host.run().state().deck.back().definition, card);
                return;
            }
        }
        FAIL() << "小铺刷新后没有可购买的卡牌";
    }

    static constexpr std::array kDatabases{"host.db", "guest.db"};
    fs::path mFolder;
    std::string mPackage;
};

TEST_F(Expedition, ShippedTowerReachesVictoryWithTwoIndependentDurableCopies)
{
    Game host(mSetup, mNames, network::makeChannel());
    Game guest(mSetup, mNames, network::makeChannel());
    auto loader = [&](std::string_view data)
    {
        return game::loadBundle(data, mFolder / "rules");
    };
    host.attach(std::make_unique<storage::Store>((mFolder / kDatabases[0]).string()),
                mPackage,
                loader);
    guest.attach(std::make_unique<storage::Store>((mFolder / kDatabases[1]).string()),
                 mPackage,
                 loader);
    ASSERT_NO_FATAL_FAILURE(startCampaign(host, guest, 2, false));
    SCOPED_TRACE(host.run().generation().seed);
    ASSERT_NO_FATAL_FAILURE(settle(host, guest));
    ASSERT_EQ(host.run().avatars().size(), 2U);
    ASSERT_EQ(mSetup.loadouts.size(), 5U);
    for (std::size_t seat = 0; seat < 2; ++seat)
    {
        const auto& deck = host.run().state(seat).deck;
        EXPECT_EQ(deck, guest.run().state(seat).deck);
        const auto& kit = mSetup.loadouts.at(host.run().avatars()[seat]);
        EXPECT_TRUE(std::ranges::equal(deck, kit.deck, {}, &battle::BattleCard::definition));
    }
    // 保留第二条主路。第四层由模板随机分配战斗或营地。
    std::size_t floor = 0;
    for (unsigned layer = 1; layer <= 3; ++layer)
    {
        for (const auto node : {12U, 22U, 32U, 42U, 51U})
        {
            SCOPED_TRACE(layer);
            SCOPED_TRACE(node);
            for (std::size_t seat = 0; seat < 2; ++seat)
            {
                auto& game = seat ? guest : host;
                const auto& bag = game.run().state(seat).inventory;
                if (!bag.bag.empty() && (!bag.weapon || game.run().hasOverflow()))
                {
                    const auto item = bag.bag.front();
                    press(game, Action::Inventory);
                    press(game, Action::SelectItem, item);
                    press(game, bag.weapon ? Action::DiscardGear : Action::Equip, item);
                    settle(host, guest);
                }
            }
            if (layer == 3 && node == 51)
            {
                const auto balance = guest.run().balance(1);
                const auto deck = guest.run().state(1).deck.size();
                press(guest, Action::RemoveCard);
                press(guest, Action::SelectItem);
                press(guest, Action::ConfirmRemoval);
                settle(host, guest);
                EXPECT_EQ(host.run().balance(1), balance - mSetup.economy.removePrice);
                EXPECT_EQ(host.run().state(1).deck.size() + 1, deck);
            }
            ASSERT_EQ(host.run().state().phase, RunPhase::Map);
            press(host, Action::Route, node);
            settle(host, guest);
            EXPECT_EQ(guest.run().state().routeVote, node);
            press(guest, Action::Route, node);
            settle(host, guest);
            if (!host.run().state().path.empty())
            {
                ASSERT_EQ(host.run().state().path.back(), node);
            }
            const auto phase = host.run().state().phase;
            if (phase == RunPhase::Battle)
            {
                ASSERT_NO_FATAL_FAILURE(battleToCompletion(host, guest));
            }
            else if (node == 22)
            {
                ASSERT_EQ(phase, RunPhase::Shop);
                ASSERT_NO_FATAL_FAILURE(shop(host, guest));
            }
            else if (node == 32)
            {
                ASSERT_EQ(phase, RunPhase::Story);
                agree(host, guest, 1, 1);
                ASSERT_EQ(guest.run().findNode(node)->storyStep, 10U);
                agree(host, guest, 11, 12);
            }
            else if (phase == RunPhase::Shop || phase == RunPhase::Story)
            {
                agree(host, guest, 0, 0);
            }
            ASSERT_EQ(host.run().state().phase,
                      node == 51 && layer == 3 ? RunPhase::Victory : RunPhase::Map);
            ASSERT_NO_FATAL_FAILURE(verifyCheckpoints(host, guest, ++floor));
        }
    }
    EXPECT_EQ(guest.run().state().phase, RunPhase::Victory);
}
} // namespace
} // namespace milk::viewmodel

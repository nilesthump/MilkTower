#include "Fixture.hpp"
#include "milk/ports/Fields.hpp"

namespace milk::viewmodel
{
namespace
{
using ports::LinkState;
using ports::Message;
using ports::Packet;
// 只在 TCP 边界干预帧顺序，使用正式编解码、权威结算和两份独立的客户端投影。
struct Cable
{
    std::array<LinkState, 2> state{};
    std::array<std::deque<std::string>, 2> frames;
    void disconnect()
    {
        state.fill(LinkState::Closed);
        frames = {};
    }
    void amend(unsigned to, auto edit)
    {
        auto codec = network::makeChannel();
        auto& bytes = frames.at(to).front();
        auto packet = codec.decode(bytes);
        ASSERT_TRUE(packet);
        edit(*packet);
        bytes = codec.encode(*packet);
    }
};
class Socket final : public ports::ILink
{
public:
    Socket(Cable& cable, unsigned id)
        : mCable(cable),
          mId(id)
    {
    }
    void host(std::uint16_t) override
    {
        mCable.state[mId] = LinkState::Hosting;
    }
    void search(std::uint16_t) override
    {
        mCable.state[mId] = LinkState::Searching;
    }
    void join(ports::Endpoint) override
    {
        if (mCable.state[1 - mId] == LinkState::Hosting)
        {
            mCable.state.fill(LinkState::Connected);
        }
        else
        {
            mCable.state[mId] = LinkState::Failed;
        }
    }
    void close() override
    {
        if (state() == LinkState::Connected)
        {
            mCable.disconnect();
        }
        else
        {
            mCable.state[mId] = LinkState::Closed;
        }
    }
    void poll() override {}
    LinkState state() const override
    {
        return mCable.state[mId];
    }
    ports::Endpoint local() const override
    {
        return {"127.0.0.1", 37621};
    }
    std::vector<ports::Endpoint> rooms() const override
    {
        return {local()};
    }
    bool send(std::string frame) override
    {
        if (state() != LinkState::Connected || frame.size() > 16384)
        {
            return false;
        }
        mCable.frames[1 - mId].push_back(std::move(frame));
        return true;
    }
    std::optional<std::string> receive() override
    {
        auto& queue = mCable.frames[mId];
        if (queue.empty())
        {
            return {};
        }
        auto bytes = std::move(queue.front());
        queue.pop_front();
        return bytes;
    }

private:
    Cable& mCable;
    unsigned mId;
};
class Recovery : public Coop
{
protected:
    Cable mWire;
    ports::Channel endpoint(unsigned player)
    {
        auto channel = network::makeChannel();
        channel.link = std::make_unique<Socket>(mWire, player);
        return channel;
    }
    void lost(Game& host, Game& guest)
    {
        mWire.disconnect();
        pump(host,
             guest,
             [&]
             {
                 return host.room().canReconnect() && guest.room().canReconnect();
             });
    }
    static void advance(Game& game)
    {
        Screen frame;
        game.tick(true, frame);
    }
};

TEST_F(Recovery, CampaignGuestReconnectAndRehostPreserveOriginalWallet)
{
    auto package = game::bundle(MILK_CONTENT_DIR);
    auto loader = [](std::string_view data)
    {
        return game::loadBundle(data, std::filesystem::temp_directory_path());
    };
    auto content = loader(package);
    ASSERT_TRUE(content);
    Game host(content->first, content->second, endpoint(0)),
        guest(content->first, content->second, endpoint(1));
    guest.attach(std::make_unique<storage::Store>(":memory:"), package, loader);
    ASSERT_NO_FATAL_FAILURE(startCampaign(host, guest, 3, false));
    press(guest, Action::RemoveCard);
    press(guest, Action::SelectItem);
    press(guest, Action::ConfirmRemoval);
    ASSERT_FALSE(mWire.frames[0].empty());
    mWire.frames[0].push_back(mWire.frames[0].front());
    sync(host, guest);
    advance(host);
    advance(guest);
    EXPECT_EQ(host.run().balance(1), 12);
    EXPECT_EQ(guest.run().state(1).deck.size(), 24U);
    EXPECT_EQ(host.run().ledger().size(), 3U);
    press(host, Action::Route, 11);
    sync(host, guest);
    press(guest, Action::Route, 11);
    sync(host, guest);
    ASSERT_TRUE(host.run().battleState());
    const auto snapshot = *host.run().battleState();
    const auto wallets = host.run().wallets();
    const auto ledger = host.run().ledger();
    lost(host, guest);
    press(host, Action::Reconnect);
    press(guest, Action::Reconnect);
    pump(host,
         guest,
         [&]
         {
             return guest.room().phase() == RoomPhase::Active;
         });
    sync(host, guest);
    EXPECT_EQ(snapshot, *guest.run().battleState());
    EXPECT_EQ(guest.run().wallets(), wallets);
    lost(host, guest);
    press(guest, Action::SaveAndExit);
    pump(host,
         guest,
         [&]
         {
             return guest.room().phase() == RoomPhase::Offline;
         });
    press(guest, Action::Resume);
    ASSERT_TRUE(guest.run().battleState());
    EXPECT_EQ(*guest.run().battleState(), snapshot);
    EXPECT_EQ(guest.run().balance(0), 12);
    EXPECT_EQ(guest.run().playerId(0), 1U);
    EXPECT_EQ(guest.run().wallets(), wallets);
    EXPECT_EQ(guest.run().ledger(), ledger);
    press(guest, Action::Restart);
    press(guest, Action::Rehost);
    Game next(content->first, content->second, endpoint(0));
    press(next, Action::Search);
    advance(next);
    press(next, Action::Join);
    pump(guest,
         next,
         [&]
         {
             return next.room().phase() == RoomPhase::Lobby;
         });
    EXPECT_TRUE(next.room().draft().continuing);
    press(guest, Action::DraftNext);
    press(next, Action::DraftNext);
    press(next, Action::Ready);
    pump(guest,
         next,
         [&]
         {
             return guest.room().readyToStart();
         });
    press(guest, Action::Begin);
    pump(guest,
         next,
         [&]
         {
             return next.room().phase() == RoomPhase::Active;
         });
    sync(guest, next);
    EXPECT_EQ(next.run().balance(1), 25);
    EXPECT_EQ(next.run().wallets(), wallets);
    EXPECT_EQ(next.run().ledger(), ledger);
    EXPECT_EQ(next.run().state(1).deck.size(), 24U);
}
TEST_F(Recovery, SaveAndExitPersistsLatestL1AndReopensWithAllCards)
{
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    auto load = [&](std::string_view)
    {
        return std::optional<game::Content>{{mSetup, mNames}};
    };
    host.attach(std::make_unique<storage::Store>(":memory:"), "rules", load);
    guest.attach(std::make_unique<storage::Store>(":memory:"), "rules", load);
    start(host, guest);
    press(host, Action::Route, 11);
    sync(host, guest);
    press(host, Action::Select);
    press(host, Action::Target);
    sync(host, guest);
    const auto pending = *host.run().battleState();
    lost(host, guest);
    press(host, Action::SaveAndExit);
    pump(host,
         guest,
         [&]
         {
             return host.room().phase() == RoomPhase::Offline;
         });
    press(host, Action::Resume);
    ASSERT_TRUE(host.run().battleState());
    EXPECT_EQ(*host.run().battleState(), pending);
    EXPECT_EQ(host.run().controllers(), (std::vector<std::size_t>{0, 0}));
}

TEST_F(Recovery, FailedBroadcastPreservesHostCommitAndBranchOrigin)
{
    for (const auto action : {Action::SaveAndExit, Action::TakeOver})
    {
        SCOPED_TRACE(static_cast<int>(action));
        Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
        auto store = std::make_unique<storage::Store>(":memory:");
        auto& database = *store;
        host.attach(std::move(store),
                    "rules",
                    [&](std::string_view)
                    {
                        return std::optional<game::Content>{{mSetup, mNames}};
                    });
        start(host, guest);
        press(host, Action::Route, 11);
        sync(host, guest);
        press(host, Action::Select);
        const auto prior = host.room().revision();
        // 传输层已断开，房主在下次轮询前提交出牌，直到广播时才发现断线。
        mWire.disconnect();
        press(host, Action::Target);
        ASSERT_TRUE(host.room().canReconnect());
        ASSERT_EQ(host.room().revision(), prior + 1);
        const auto pending = *host.run().battleState();
        const auto source = "lan-" + std::to_string(host.room().session().value);
        const auto revision = host.room().revision() + 1;
        press(host, action);
        if (action == Action::SaveAndExit)
        {
            pump(host,
                 guest,
                 [&]
                 {
                     return host.room().phase() == RoomPhase::Offline;
                 });
            press(host, Action::Resume);
        }
        ASSERT_TRUE(host.run().battleState());
        EXPECT_EQ(*host.run().battleState(), pending);
        const auto branch = database.restore().get();
        ASSERT_TRUE(branch.ok()) << branch.detail;
        EXPECT_EQ(branch.checkpoint.parentRunId, source);
        EXPECT_EQ(branch.checkpoint.parentRevision, revision);
    }
}

TEST_F(Recovery, RequiredPartnersAndThreeDistinctHeroesAreValidatedAtTheRoomBoundary)
{
    const auto original = game::bundle(MILK_LEGACY_DIR);
    std::string tower;
    std::vector<std::string> cards;
    std::uint32_t schema = 0;
    ASSERT_TRUE(ports::unpack(original, schema, tower, cards));
    auto change = [&](std::string key, std::string value)
    {
        auto pos = tower.find(key);
        ASSERT_NE(pos, tower.npos);
        tower.replace(pos, key.size(), value);
    };
    change("\"minParticipants\": 1", "\"minParticipants\": 2");
    change("\"minCharacters\": 1", "\"minCharacters\": 3");
    change("\"maxCharacters\": 5", "\"maxCharacters\": 3");
    change("\"avatarCount\": 5", "\"avatarCount\": 3");
    change("\"allowDuplicates\": true", "\"allowDuplicates\": false");
    auto setup =
        game::loadBundle(ports::pack(schema, tower, cards), std::filesystem::temp_directory_path());
    ASSERT_TRUE(setup);
    for (bool duplicate : {true, false})
    {
        Game host(setup->first, setup->second, endpoint(0)),
            guest(setup->first, setup->second, endpoint(1));
        ASSERT_EQ(host.room().phase(), RoomPhase::Menu);
        press(host, Action::Host);
        if (!duplicate)
        {
            press(guest, Action::ChooseHero, 1);
        }
        press(guest, Action::Search);
        advance(guest);
        press(guest, Action::Join);
        if (duplicate)
        {
            pump(host,
                 guest,
                 [&]
                 {
                     return host.room().phase() == RoomPhase::Lost;
                 });
            EXPECT_EQ(host.room().notice(), "当前模式不能重复选角");
            continue;
        }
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
        EXPECT_EQ(guest.run().avatars(), (std::vector<std::size_t>{0, 1, 2}));
        EXPECT_EQ(host.run().controllers(), (std::vector<std::size_t>{0, 1, 0}));
    }
}
TEST_F(Recovery, MissingCommitAndBrokenDeltaRequestFreshBaselineWithoutPlayback)
{
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    start(host, guest);
    press(host, Action::Route, 11);
    ASSERT_FALSE(mWire.frames[1].empty());
    mWire.frames[1].clear();
    press(host, Action::End);
    advance(guest);
    ASSERT_TRUE(guest.room().blocked());
    EXPECT_EQ(guest.run().state().phase, RunPhase::Map);
    sync(host, guest);
    EXPECT_EQ(guest.room().revision(), 2U);
    EXPECT_TRUE(guest.takePlayback().empty());
    press(host, Action::Undo);
    mWire.amend(1,
                [](Packet& p)
                {
                    p.payload.pop_back();
                });
    advance(guest);
    ASSERT_TRUE(guest.room().blocked());
    sync(host, guest);
    EXPECT_EQ(guest.room().revision(), 3U);
}

TEST_F(Recovery, DuplicatePlayAndReplyOnlySpendAndAnimateOnce)
{
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    start(host, guest);
    press(host, Action::Route, 11);
    press(host, Action::Select);
    press(host, Action::Target);
    sync(host, guest);
    press(guest, Action::Select);
    press(guest, Action::Target);
    auto& requests = mWire.frames[0];
    ASSERT_EQ(requests.size(), 1U);
    requests.push_back(requests.front());
    advance(host);
    advance(host);
    EXPECT_EQ(host.room().revision(), 3U);
    ASSERT_EQ(mWire.frames[1].size(), 2U);
    advance(guest);
    EXPECT_FALSE(guest.takePlayback().empty());
    advance(guest);
    EXPECT_TRUE(guest.takePlayback().empty());
    EXPECT_EQ(guest.room().revision(), 3U);
    EXPECT_EQ(runChecksum(guest.run()), runChecksum(host.run()));
    EXPECT_EQ(guest.run().battleState()->characters[1].energy, 2);
}

TEST_F(Recovery, LostDuringUnresolvedPlayRejoinsExactPartyThenAcceptsNextInput)
{
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    start(host, guest);
    press(host, Action::Route, 11);
    sync(host, guest);
    press(host, Action::Select);
    press(host, Action::Target);
    auto pending = *host.run().battleState();
    ASSERT_EQ(pending.pending.size(), 1U);
    press(guest, Action::End);
    lost(host, guest);
    press(host, Action::Reconnect);
    press(guest, Action::Reconnect);
    pump(host,
         guest,
         [&]
         {
             return host.room().phase() == RoomPhase::Active &&
                    guest.room().phase() == RoomPhase::Active;
         });
    EXPECT_EQ(*guest.run().battleState(), pending);
    EXPECT_TRUE(guest.takePlayback().empty());
    press(guest, Action::Pass);
    sync(host, guest);
    EXPECT_TRUE(guest.run().battleState()->pending.empty());
    EXPECT_EQ(host.room().revision(), 3U);
}

TEST_F(Recovery, TimeoutKeepsControlAndWrongTicketCannotRejoin)
{
    auto now = std::chrono::steady_clock::now();
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    host.setClock(
        [&]
        {
            return now;
        });
    start(host, guest);
    lost(host, guest);
    press(host, Action::Reconnect);
    now += std::chrono::seconds(30);
    advance(host);
    EXPECT_EQ(host.room().phase(), RoomPhase::Lost);
    EXPECT_EQ(host.run().controllers()[1], 1U);
    press(host, Action::Reconnect);
    press(guest, Action::Reconnect);
    advance(guest);
    ASSERT_FALSE(mWire.frames[0].empty());
    mWire.amend(0,
                [](Packet& p)
                {
                    ASSERT_EQ(p.kind, Message::Resync);
                    p.payload.at(0) ^= 1;
                });
    advance(host);
    EXPECT_EQ(host.room().phase(), RoomPhase::Lost);
    press(host, Action::TakeOver);
    EXPECT_EQ(host.run().controllers()[1], 0U);
    EXPECT_FALSE(host.room().canReconnect());
}

TEST_F(Recovery, MissingPortraitIsReassembledAndLocalAppearanceRemainsLocal)
{
    using application::Portraits;
    Portraits originals, local;
    for (auto& slot : originals.pixels)
    {
        slot.assign(Portraits::kBytes, 27);
    }
    local = originals;
    local.pixels[2].clear();
    local.pixels[3][0] = 42;
    auto bytes = originals.offer(local.missing());
    ASSERT_LT(bytes.size(), Portraits::kBytes + 128);
    bytes.back() ^= 1;
    EXPECT_FALSE(Portraits::read(bytes));
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    host.art(originals, {});
    int saves = 0;
    guest.art(local,
              [&](const Portraits& data)
              {
                  ++saves;
                  EXPECT_EQ(data.missing(), 0U);
                  EXPECT_EQ(data.pixels[2], originals.pixels[2]);
                  EXPECT_EQ(data.pixels[3][0], 42);
                  return true;
              });
    start(host, guest);
    ASSERT_EQ(saves, 1);
    ASSERT_TRUE(guest.screen().portraits);
    EXPECT_EQ(guest.screen().portraits->pixels[3][0], 42);
    EXPECT_EQ(runChecksum(host.run()), runChecksum(guest.run()));
}

TEST_F(Recovery, SameProtocolDifferentCoreCannotJoin)
{
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    connect(host, guest);
    advance(guest);
    mWire.amend(0,
                [](Packet& p)
                {
                    p.flags = 2;
                });
    pump(host,
         guest,
         [&]
         {
             return host.room().phase() == RoomPhase::Lost;
         });
    EXPECT_EQ(host.room().notice(), "核心规则版本不兼容");
}

TEST_F(Recovery, LateControlEpochAndConcurrentWithdrawalAreRejected)
{
    auto content =
        game::loadBundle(game::bundle(MILK_LEGACY_DIR), std::filesystem::temp_directory_path());
    ASSERT_TRUE(content);
    auto setup = content->first;
    setup.mode.teamGold = 10;
    Game host(setup, content->second, endpoint(0)), guest(setup, content->second, endpoint(1));
    press(host, Action::TeamSize);
    press(host, Action::TeamSize);
    start(host, guest);
    press(guest, Action::Route, 11);
    press(host, Action::Control);
    press(host, Action::Assign, 2);
    press(host, Action::Close);
    sync(host, guest);
    EXPECT_FALSE(host.run().state(1).routeVote);
    EXPECT_EQ(host.room().revision(), 1u);
    for (auto* player : {&guest, &host})
    {
        press(*player, Action::Wallet);
        press(*player, Action::Withdraw);
    }
    sync(host, guest);
    EXPECT_EQ(host.room().revision(), 2u);
    EXPECT_EQ(host.run().state(1).gold, setup.mode.startingGold);
    EXPECT_EQ(host.run().state(0).gold, setup.mode.startingGold + 1);
}

TEST_F(Recovery, UndoWinsOnDeadlineAndOldDeadlineCannotExpireNewWindow)
{
    using namespace std::chrono_literals;
    auto now = std::chrono::steady_clock::now();
    Game host(mSetup, mNames, endpoint(0)), guest(mSetup, mNames, endpoint(1));
    host.setClock(
        [&]
        {
            return now;
        });
    start(host, guest);
    press(host, Action::Route, 11);
    sync(host, guest);
    press(host, Action::End);
    press(guest, Action::End);
    sync(host, guest);
    advance(host);
    now += 5s;
    press(guest, Action::Undo);
    advance(host);
    sync(host, guest);
    ASSERT_EQ(host.run().battleState()->phase, battle::Phase::Choosing);
    press(guest, Action::End);
    sync(host, guest);
    advance(host);
    now += 4999ms;
    advance(host);
    EXPECT_EQ(host.run().battleState()->turn, 1U);
    now += 1ms;
    advance(host);
    sync(host, guest);
    EXPECT_EQ(host.run().battleState()->turn, 2U);
    now += 10s;
    advance(host);
    EXPECT_EQ(host.run().battleState()->turn, 2U);
}

TEST_F(Recovery, QueuedTouchBurstCannotApplyToUnseenFrame)
{
    using namespace std::chrono_literals;
    Client client{Game(mSetup, mNames)};
    auto click = [&](Action action)
    {
        const auto& frame = client.screen();
        auto b = std::ranges::find(frame.buttons, action, &Button::action);
        ASSERT_NE(b, frame.buttons.end());
        const auto r = b->rect;
        for (unsigned i = 0; i < 512; ++i)
        {
            client.tap(r.x + r.w / 2, r.y + r.h / 2);
        }
        client.suspend();
    };
    auto wait = [&]
    {
        const auto end = std::chrono::steady_clock::now() + 2s;
        while (!client.poll())
        {
            ASSERT_LT(std::chrono::steady_clock::now(), end);
            std::this_thread::sleep_for(1ms);
        }
    };
    click(Action::Route);
    wait();
    ASSERT_TRUE(client.screen().battle);
    click(Action::End);
    wait();
    EXPECT_NE(std::ranges::find(client.screen().buttons, Action::Undo, &Button::action),
              client.screen().buttons.end());
    EXPECT_FALSE(client.poll());
}
} // namespace
} // namespace milk::viewmodel

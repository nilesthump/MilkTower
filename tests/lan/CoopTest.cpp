#include "Fixture.hpp"
namespace milk::viewmodel
{
namespace
{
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

TEST_F(Coop, HostTransfersMissingRulesAndBothMachinesResumePendingPlayOffline)
{
    const std::filesystem::path root{MILK_LEGACY_DIR};
    const auto dir = std::filesystem::temp_directory_path() /
                     ("tower-restore-" +
                      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(dir);
    const auto package = game::bundle(root);
    auto loader = [&](std::string_view data)
    {
        return game::loadBundle(data, dir / "rules");
    };
    auto content = loader(package);
    ASSERT_TRUE(content);
    const auto hostFile = (dir / "host.db").string(), guestFile = (dir / "guest.db").string();
    std::optional<battle::BattleState> pending;
    {
        Game host(content->first, content->second, network::makeChannel());
        Game guest(mSetup, mNames, network::makeChannel());
        host.attach(std::make_unique<storage::Store>(hostFile), package, loader);
        guest.attach(std::make_unique<storage::Store>(guestFile), "local", loader);
        start(host, guest);
        press(host, Action::Route, 11);
        sync(host, guest);
        ASSERT_EQ(host.run().state().phase, RunPhase::Map);
        EXPECT_EQ(guest.run().state(0).routeVote, 11u);
        press(guest, Action::Route, 11);
        sync(host, guest);
        ASSERT_EQ(host.run().state().phase, RunPhase::Battle);
        const auto& hero = host.run().battleState()->characters[0];
        auto found = std::ranges::find_if(
            hero.hand,
            [&](const auto& card)
            {
                const auto& cards = content->first.cards;
                const auto def =
                    std::ranges::find(cards, card.definition, &battle::CardDefinition::id);
                return std::ranges::any_of(def->steps,
                                           [](const auto& effect)
                                           {
                                               return std::holds_alternative<battle::Attack>(
                                                   effect);
                                           });
            });
        ASSERT_NE(found, hero.hand.end());
        const auto id = static_cast<std::uint32_t>(found->id);
        const auto hand = host.screen().hand;
        const auto slot = std::ranges::find(hand, id, &HandCard::id)->slot;
        if (slot != 0)
        {
            ASSERT_TRUE(host.rotateHand(static_cast<int>(slot)));
        }
        press(host, Action::Select);
        auto frame = host.screen();
        press(host,
              std::ranges::find(frame.buttons, Action::Use, &Button::action) != frame.buttons.end()
                  ? Action::Use
                  : Action::Target);
        sync(host, guest);
        pending = *host.run().battleState();
        ASSERT_EQ(pending->pending.size(), 1U);
        host.suspend();
        guest.suspend();
    }
    // 使用访客的独立副本开房，原房主只通过网络重新加入。
    const auto backup = (dir / "rehost.db").string();
    std::filesystem::copy_file(guestFile, backup);
    {
        Game guest(mSetup, mNames, network::makeChannel());
        guest.attach(std::make_unique<storage::Store>(backup), "local", loader);
        press(guest, Action::Resume);
        ASSERT_TRUE(guest.run().battleState());
        const auto retained = guest.run().generation().seed;
        press(guest, Action::Restart);
        press(guest, Action::Rehost);
        Game original(content->first, content->second, network::makeChannel());
        original.attach(std::make_unique<storage::Store>((dir / "joining.db").string()),
                        package,
                        loader);
        pump(guest,
             original,
             [&]
             {
                 return guest.room().local().port != 0;
             });
        press(original, Action::Lan);
        press(original, Action::ChooseHero, 2);
        press(original, Action::Search);
        for (const auto c : std::string_view("127.0.0.1"))
        {
            press(original, Action::Keypad, std::string_view("123456789.0").find(c));
        }
        press(original, Action::Connect);
        pump(guest,
             original,
             [&]
             {
                 return original.room().phase() == RoomPhase::Lobby;
             });
        press(original, Action::Ready);
        pump(guest,
             original,
             [&]
             {
                 return guest.room().readyToStart();
             });
        press(guest, Action::Begin);
        pump(guest,
             original,
             [&]
             {
                 return original.room().phase() == RoomPhase::Active;
             });
        sync(guest, original);
        ASSERT_TRUE(original.run().battleState());
        EXPECT_EQ(*original.run().battleState(), *pending);
        EXPECT_EQ(original.run().generation().seed, retained);
        EXPECT_FALSE(guest.room().parent().run.value.empty());
        EXPECT_EQ(guest.room().parent().run.value, original.room().parent().run.value);
        EXPECT_EQ(guest.room().parent().revision, original.room().parent().revision);
        press(original, Action::Pass);
        sync(guest, original);
        EXPECT_TRUE(guest.run().battleState()->pending.empty());
    }
    for (const auto& file : {hostFile, guestFile})
    {
        storage::Store audit(file);
        auto source = audit.restore().get();
        ASSERT_TRUE(source.ok()) << source.detail;
        EXPECT_EQ(source.checkpoint.packages.front().data, package);
        Game solo(mSetup, mNames);
        solo.attach(std::make_unique<storage::Store>(file), "local", loader);
        press(solo, Action::Resume);
        ASSERT_TRUE(solo.run().battleState());
        EXPECT_EQ(*solo.run().battleState(), *pending);
        EXPECT_EQ(solo.run().controllers(), (std::vector<std::size_t>{0, 0}));
        EXPECT_EQ(solo.room().phase(), RoomPhase::Offline);
        press(solo, Action::SwitchSeat, 1);
        press(solo, Action::Pass);
        EXPECT_TRUE(solo.run().battleState()->pending.empty());
        auto fork = audit.restore().get();
        ASSERT_TRUE(fork.ok());
        EXPECT_EQ(fork.checkpoint.parentRunId, source.checkpoint.runId);
        EXPECT_NE(fork.checkpoint.runId, source.checkpoint.runId);
    }
    std::filesystem::remove_all(dir);
}

TEST_F(Coop, MainMenuDraftDoesNotCreateFundsOrOverwriteTheSavedRun)
{
    const auto data = game::bundle(MILK_CONTENT_DIR);
    auto load = [](std::string_view bytes)
    {
        return game::loadBundle(bytes, std::filesystem::temp_directory_path());
    };
    auto config = load(data);
    ASSERT_TRUE(config);
    Game solo(config->first, config->second, network::makeChannel());
    solo.attach(std::make_unique<storage::Store>(":memory:"), data, load);
    press(solo, Action::Lan);
    solo.back();
    press(solo, Action::Search);
    solo.back();
    press(solo, Action::Solo);
    press(solo, Action::TeamSize, 3);
    press(solo, Action::DraftNext);
    press(solo, Action::ChooseHero, 1);
    press(solo, Action::DraftSeat, 2);
    press(solo, Action::ChooseHero, 1);
    EXPECT_TRUE(solo.run().state().deck.empty());
    EXPECT_TRUE(solo.run().ledger().empty());
    solo.suspend();
    solo.back();
    solo.back();
    press(solo, Action::Solo);
    press(solo, Action::DraftNext);
    press(solo, Action::ChooseHero, 4);
    press(solo, Action::Begin);
    EXPECT_EQ(solo.run().balance(0), 23);
    EXPECT_EQ(solo.run().state().deck.size(), 25u);
    EXPECT_EQ(solo.run().ledger().size(), 1U);
    press(solo, Action::Restart);
    press(solo, Action::NewRun);
    Game other(mSetup, mNames);
    pump(solo,
         other,
         [&]
         {
             const auto frame = solo.screen();
             return std::ranges::any_of(frame.buttons,
                                        [](const Button& b)
                                        {
                                            return b.action == Action::Resume;
                                        });
         });
    press(solo, Action::Resume);
    EXPECT_EQ(solo.run().ledger().size(), 1U);
    EXPECT_EQ(solo.run().balance(0), 23);
    press(solo, Action::Restart);
    press(solo, Action::NewRun);
    press(solo, Action::Exit);
    EXPECT_TRUE(solo.screen().exitRequested);
}

TEST_F(Coop, FiveCharactersCanVoteSwitchTransferAndTakeOver)
{
    auto content =
        game::loadBundle(game::bundle(MILK_CONTENT_DIR), std::filesystem::temp_directory_path());
    ASSERT_TRUE(content);
    Game host(content->first, content->second, network::makeChannel());
    Game guest(content->first, content->second, network::makeChannel());
    ASSERT_NO_FATAL_FAILURE(startCampaign(host, guest, 5, true));
    ASSERT_EQ(host.run().seats(), 5U);
    press(host, Action::Control);
    press(host, Action::Assign, 4);
    sync(host, guest);
    EXPECT_EQ(guest.run().controllers().back(), 1U);
    press(host, Action::Close);
    press(guest, Action::SwitchSeat, 4);
    press(guest, Action::Route, 11);
    press(host, Action::Route, 11);
    sync(host, guest);
    ASSERT_EQ(host.run().state().phase, RunPhase::Battle);
    press(guest, Action::EndAll);
    sync(host, guest);
    EXPECT_TRUE(host.run().battleState()->characters.at(4).hasEnded);
    EXPECT_FALSE(host.run().battleState()->characters.at(2).hasEnded);
    press(guest, Action::Leave);
    press(guest, Action::NewRun);
    pump(host,
         guest,
         [&]
         {
             return host.room().phase() == RoomPhase::Lost;
         });
    const auto prior = *host.run().battleState();
    press(host, Action::TakeOver);
    ASSERT_EQ(host.room().phase(), RoomPhase::Offline);
    EXPECT_EQ(host.run().controllers(), std::vector<std::size_t>(5, 0));
    EXPECT_EQ(*host.run().battleState(), prior);
}

class FailNode final : public ports::IStore
{
public:
    std::future<ports::Result> save(ports::Checkpoint point) override
    {
        if (point.level == ports::Level::L3 && !mFailed)
        {
            mFailed = true;
            std::promise<ports::Result> reply;
            reply.set_value({ports::Status::IoError, {}, "模拟存储空间不足"});
            return reply.get_future();
        }
        return mStore.save(std::move(point));
    }
    std::future<ports::Result> restore(std::string run, std::optional<ports::Level> level) override
    {
        return mStore.restore(std::move(run), level);
    }
    std::future<ports::Result>
    fork(std::string run, std::string child, std::optional<ports::Level> level) override
    {
        return mStore.fork(std::move(run), std::move(child), level);
    }
    std::future<ports::Result> install(ports::Package package) override
    {
        return mStore.install(std::move(package));
    }

private:
    storage::Store mStore{":memory:"};
    bool mFailed = false;
};

TEST_F(Coop, NodeWaitsForBothTransactionsAndRetryDoesNotDuplicateLoot)
{
    auto& first = mSetup.nodes.front();
    for (auto& enemy : first.enemies)
    {
        enemy.body.health = enemy.body.maxHealth = 5;
    }
    Game host(mSetup, mNames, network::makeChannel()),
        guest(mSetup, mNames, network::makeChannel());
    auto load = [&](std::string_view)
    {
        return std::optional<game::Content>{{mSetup, mNames}};
    };
    host.attach(std::make_unique<storage::Store>(":memory:"), "rules", load);
    guest.attach(std::make_unique<FailNode>(), "rules", load);
    start(host, guest);
    press(host, Action::Route, 11);
    sync(host, guest);
    const auto& enemies = host.run().battleState()->enemies;
    press(guest, Action::Select);
    press(guest, Action::Target, static_cast<unsigned>(enemies.back().id));
    press(host, Action::Select);
    press(host, Action::Target, static_cast<unsigned>(enemies.front().id));
    sync(host, guest);
    ASSERT_EQ(host.run().state().phase, RunPhase::Reward);
    press(guest, Action::Take);
    press(host, Action::Take);
    sync(host, guest);
    pump(host,
         guest,
         [&]
         {
             const auto frame = guest.screen();
             return std::ranges::find(frame.buttons, Action::RetrySave, &Button::action) !=
                    frame.buttons.end();
         });
    EXPECT_TRUE(host.room().blocked());
    EXPECT_TRUE(guest.room().blocked());
    EXPECT_THROW(press(host, Action::Route, 21), std::runtime_error);
    const auto hash = runChecksum(guest.run());
    press(guest, Action::RetrySave);
    pump(host,
         guest,
         [&]
         {
             return !host.room().blocked() && !guest.room().blocked();
         });
    EXPECT_EQ(runChecksum(host.run()), hash);
    EXPECT_EQ(guest.run().state(1).deck.size(), 11u);
    EXPECT_EQ(host.run().state(0).deck.size(), 11u);
    press(host, Action::Route, 21);
    sync(host, guest);
    pump(host,
         guest,
         [&]
         {
             return !host.room().blocked() && !guest.room().blocked();
         });
    EXPECT_EQ(host.run().state().path.size(), 2u);
}

TEST_F(Coop, UnknownPacketVersionAndUndeclaredContentAreRejected)
{
    auto c = network::makeChannel();
    auto p = c.encode({ports::Message::Hello});
    p[1] = static_cast<char>(42);
    EXPECT_FALSE(c.decode(p));
    const auto tmp = std::filesystem::temp_directory_path();
    auto data = game::bundle(MILK_CONTENT_DIR);
    data[0] = static_cast<char>(42);
    EXPECT_FALSE(game::loadBundle(data, tmp));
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

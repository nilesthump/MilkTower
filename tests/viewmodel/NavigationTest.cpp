#include "milk/viewmodel/Game.hpp"

#include "milk/application/Archive.hpp"
#include "milk/application/Run.hpp"
#include "milk/ports/Fields.hpp"
#include "milk/ports/Store.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace milk::viewmodel
{
namespace
{
using application::RunPhase;
using battle::DefinitionId;
constexpr DefinitionId kAttack{1};
constexpr DefinitionId kShield{2};
constexpr application::NodeId kTower{9};

application::RunSetup tower()
{
    application::RunSetup setup;
    setup.mode.maxCharacters = 5;
    setup.mode.startingGold = 20;
    setup.mode.transfers = {true, true, true};
    setup.deck.assign(7, kAttack);
    setup.cards = {{kAttack, 1, {battle::Attack{12}}},
                   {kShield, 0, std::vector<battle::Step>(12, battle::Shield{1})}};
    setup.entries = {kTower};
    setup.nodes = {{kTower,
                    "塔顶",
                    application::NodeKind::Boss,
                    {},
                    {{battle::EnemyId{1}, battle::Fighter{12, 12}, 1}}}};
    return setup;
}

Names labels()
{
    return {{kAttack, "攻击"}, {kShield, "护盾"}};
}

bool has(const Game& game, Action action)
{
    const auto frame = game.screen();
    return std::ranges::find(frame.buttons, action, &Button::action) != frame.buttons.end();
}

Button button(const Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    for (const auto& b : game.screen().buttons)
    {
        if (b.action == action && (!id || b.id == *id))
        {
            return b;
        }
    }
    throw std::runtime_error("按钮不可用 " + std::to_string(static_cast<int>(action)));
}

void press(Game& game, Action action, std::optional<std::uint32_t> id = {})
{
    const auto rect = button(game, action, id).rect;
    game.tap(rect.x + rect.w / 2, rect.y + rect.h / 2);
}

std::uint32_t center(const Game& game)
{
    return game.screen().hand.back().id;
}

TEST(Navigation, NestedPanelsRestoreEachPageThenReturnToSelectedCard)
{
    auto setup = tower();
    setup.deck.push_back(kShield);
    Game game(setup, labels());
    press(game, Action::Route);
    const auto initial = *game.run().battleState();
    const auto selected = center(game);
    press(game, Action::Select, selected);
    press(game, Action::Restart);
    press(game, Action::Deck);
    press(game, Action::Next);
    EXPECT_FALSE(has(game, Action::Next));
    press(game, Action::InspectPile, 2);
    EXPECT_FALSE(has(game, Action::InspectPile));
    EXPECT_FALSE(has(game, Action::Select));
    EXPECT_FALSE(game.rotateHand(-1));
    press(game, Action::Next);
    EXPECT_TRUE(has(game, Action::Previous));
    game.back();
    ASSERT_TRUE(has(game, Action::InspectPile));
    EXPECT_TRUE(has(game, Action::Previous));
    EXPECT_FALSE(has(game, Action::Next));
    press(game, Action::Close);
    ASSERT_TRUE(has(game, Action::NewRun));
    EXPECT_FALSE(has(game, Action::Select));
    game.back();
    EXPECT_EQ(center(game), selected);
    EXPECT_TRUE(game.screen().hand.back().raised);
    EXPECT_EQ(*game.run().battleState(), initial);
}

TEST(Navigation, MapDeckDetailDoesNotRequireABattleAndClosingRestoresRouteFocus)
{
    auto setup = tower();
    setup.mode.maxCharacters = 1;
    setup.mode.maxParticipants = 1;
    setup.mode.avatarCount = 2;
    Game game(setup, labels());
    EXPECT_FALSE(has(game, Action::Lan));
    EXPECT_FALSE(has(game, Action::TeamSize));
    EXPECT_EQ(std::ranges::count(game.screen().buttons, Action::ChooseHero, &Button::action), 2);
    const auto route = button(game, Action::Route).rect;
    press(game, Action::Deck);
    press(game, Action::InspectPile);
    game.tap(route.x + route.w / 2, route.y + route.h / 2);
    EXPECT_EQ(game.run().state().phase, RunPhase::Map);
    EXPECT_FALSE(has(game, Action::Route));
    game.back();
    EXPECT_TRUE(has(game, Action::InspectPile));
    game.back();
    EXPECT_TRUE(has(game, Action::Route));
    EXPECT_EQ(game.screen().overlayStart, SIZE_MAX);
}

TEST(Navigation, FifthSeatKeepsItsOwnSelectionUntilTheWindowChanges)
{
    auto setup = tower();
    // 固定首领生命，验证仅末席登记的攻击不会被全部结束撤销。
    setup.scale = {{1, 100}};
    Game game(setup, labels());
    for (int i = 1; i < 5; ++i)
    {
        press(game, Action::TeamSize);
    }
    ASSERT_EQ(game.run().seats(), 5U);
    press(game, Action::Wallet);
    press(game, Action::GiveGold, 4);
    EXPECT_EQ(game.run().state(4).gold, 21);
    game.back();
    press(game, Action::Route);
    const auto front = center(game);
    press(game, Action::Select, front);
    press(game, Action::SwitchSeat, 4);
    EXPECT_FALSE(has(game, Action::Target));
    ASSERT_TRUE(game.rotateHand(-1));
    const auto rear = center(game);
    EXPECT_NE(front, rear);
    press(game, Action::Select, rear);
    press(game, Action::SwitchSeat, 0);
    EXPECT_EQ(center(game), front);
    EXPECT_TRUE(has(game, Action::Target));
    press(game, Action::SwitchSeat, 4);
    EXPECT_EQ(center(game), rear);
    ASSERT_TRUE(has(game, Action::Target));
    const auto arrow = button(game, Action::Previous).rect;
    const auto all = button(game, Action::EndAll).rect;
    EXPECT_LE(arrow.y + arrow.h, all.y);
    press(game, Action::Target);
    const auto& pending = game.run().battleState()->pending;
    ASSERT_EQ(pending.size(), 1U);
    EXPECT_EQ(pending.front().source, battle::CharacterId{5});
    press(game, Action::EndAll);
    ASSERT_EQ(game.run().state().phase, RunPhase::Victory);
    for (const auto& hero : kHeroes)
    {
        const auto frame = game.screen();
        EXPECT_NE(std::ranges::find(frame.items, hero.sprite, &Item::value), frame.items.end());
    }
}

Game endWithPendingAttack()
{
    auto setup = tower();
    setup.scale = {{1, 100}};
    setup.cards[0].steps = {battle::Attack{3, 2}};
    Game game(setup, labels());
    press(game, Action::TeamSize);
    press(game, Action::Route);
    press(game, Action::SwitchSeat, 1);
    press(game, Action::Select, center(game));
    press(game, Action::Target);
    EXPECT_EQ(game.run().battleState()->pending.size(), 1U);
    press(game, Action::EndAll);
    return game;
}

TEST(Navigation, EndAllPreservesEarlierSeatsResolutionWhenLaterSeatsStillHaveEnergy)
{
    auto game = endWithPendingAttack();
    const auto& state = *game.run().battleState();
    ASSERT_EQ(state.phase, battle::Phase::Grace);
    ASSERT_EQ(state.enemies.front().body.health, 6);
    const auto beats = game.takePlayback();
    ASSERT_EQ(beats.size(), 2U);
    EXPECT_EQ(beats[0].source, 3);
    EXPECT_EQ(beats[1].source, 3);
    EXPECT_EQ(beats[0].impacts.at(0).hp, 9);
    EXPECT_EQ(beats[1].impacts.at(0).hp, 6);
}

TEST(Navigation, SoloGraceTimeoutStartsFreshPlaybackEvenIfEndAllWasNotDrained)
{
    using namespace std::chrono_literals;
    auto game = endWithPendingAttack();
    std::chrono::steady_clock::time_point now{};
    game.setClock(
        [&]
        {
            return now;
        });
    Screen before;
    game.tick(true, before);
    now += 5s;
    ASSERT_TRUE(game.tick(true, before));
    ASSERT_EQ(game.run().battleState()->turn, 2U);
    const auto beats = game.takePlayback();
    ASSERT_EQ(beats.size(), 1U);
    EXPECT_EQ(beats.front().source, 1);
    EXPECT_EQ(beats.front().impacts.at(0).target, 0);
}

TEST(Navigation, GraceWaitsWhileSoloDialogIsOpenAndDiscardsOldFocusAfterNextTurn)
{
    using namespace std::chrono_literals;
    std::chrono::steady_clock::time_point now{};
    Game game(tower(), labels());
    game.setClock(
        [&]
        {
            return now;
        });
    press(game, Action::TeamSize);
    press(game, Action::Route);
    press(game, Action::Select, center(game));
    press(game, Action::SwitchSeat, 1);
    press(game, Action::EndAll);
    ASSERT_EQ(game.run().battleState()->phase, battle::Phase::Grace);
    Screen before;
    game.tick(true, before);
    press(game, Action::Deck);
    now += 6s;
    game.tick(true, before);
    EXPECT_EQ(game.run().battleState()->turn, 1U);
    game.back();
    game.tick(true, before);
    now += 5s;
    game.tick(true, before);
    ASSERT_EQ(game.run().battleState()->turn, 2U);
    press(game, Action::SwitchSeat, 0);
    EXPECT_FALSE(has(game, Action::Target));
    EXPECT_TRUE(has(game, Action::Select));
}

TEST(Navigation, NonDamageReactionsAndSummonMapToTheCorrectPlaybackSlots)
{
    auto setup = tower();
    auto& enemies = setup.nodes[0].enemies;
    enemies.push_back({battle::EnemyId{2}, battle::Fighter{12, 12}, 1});
    using namespace battle;
    enemies[1].body.reactions = {
        {ReactionKind::Counter, 0, 1, 2, 0, Condition::Damaged, ReactionEffect::Heal},
        {ReactionKind::Death, 0, 1, 3, 0, Condition::Damaged, ReactionEffect::Summon}};
    setup.cards[0].steps = {Attack{12},
                            Attack{4, 1, Target::AllEnemies},
                            Attack{12, 1, Target::AllEnemies}};
    Game game(setup, labels());
    press(game, Action::Route);
    press(game, Action::Select, center(game));
    press(game, Action::Target, 1);
    const auto beats = game.takePlayback();
    ASSERT_EQ(beats.size(), 5U);
    EXPECT_EQ(beats[2].source, 2);
    EXPECT_EQ(beats[2].heal, 2);
    EXPECT_EQ(beats[3].impacts.at(0).hp, 0);
    EXPECT_EQ(beats[4].source, 1);
    EXPECT_TRUE(beats[4].impacts.at(0).revived);
    EXPECT_EQ(beats[4].impacts.at(0).hp, 3);
    EXPECT_EQ(game.run().state().phase, RunPhase::Battle);
}

class HostLink final : public ports::ILink
{
public:
    void host(std::uint16_t) override
    {
        mState = ports::LinkState::Hosting;
    }
    void search(std::uint16_t) override {}
    void join(ports::Endpoint) override {}
    void close() override
    {
        mState = ports::LinkState::Idle;
    }
    void poll() override {}
    ports::LinkState state() const override
    {
        return mState;
    }
    ports::Endpoint local() const override
    {
        return {"127.0.0.1", 37621};
    }
    std::vector<ports::Endpoint> rooms() const override
    {
        return {};
    }
    bool send(std::string) override
    {
        return false;
    }
    std::optional<std::string> receive() override
    {
        return {};
    }

private:
    ports::LinkState mState = ports::LinkState::Idle;
};

class SavedParty final : public ports::IStore
{
public:
    explicit SavedParty(const application::Run& run)
    {
        mPoint.runId = "existing";
        mPoint.revision = 2;
        mPoint.packages.push_back({"tower", "v1", "v1", "rules"});
        mPoint.payload =
            ports::pack(application::runChecksum(run),
                        application::RunArchive::encode(application::RunArchive::capture(run)));
    }

    std::future<ports::Result> save(ports::Checkpoint point) override
    {
        mPoint = std::move(point);
        return result();
    }

    std::future<ports::Result> restore(std::string, std::optional<ports::Level>) override
    {
        return result();
    }

    std::future<ports::Result>
    fork(std::string, std::string child, std::optional<ports::Level>) override
    {
        mPoint.runId = std::move(child);
        return result();
    }

    std::future<ports::Result> install(ports::Package) override
    {
        return result();
    }

private:
    ports::Checkpoint mPoint;
    std::future<ports::Result> result() const
    {
        std::promise<ports::Result> ready;
        ready.set_value({ports::Status::Ok, mPoint, {}});
        return ready.get_future();
    }
};

ports::Channel testChannel()
{
    return {std::make_unique<HostLink>(),
            [](const ports::Packet&)
            {
                return std::string{};
            },
            [](std::string_view)
            {
                return std::optional<ports::Packet>{};
            }};
}

TEST(Navigation, MandatoryDuoModeCreatesBothSeatsAndReturnsToLobbyAfterRestart)
{
    auto setup = tower();
    setup.mode.minParticipants = 2;
    Game lobby(setup, labels(), testChannel());
    EXPECT_EQ(lobby.room().phase(), application::RoomPhase::Menu);
    EXPECT_EQ(lobby.run().controllers(), (std::vector<std::size_t>{0, 1}));
    EXPECT_FALSE(has(lobby, Action::Route));

    auto party = setup;
    party.seats = 2;
    party.controllers = {0, 1};
    auto run = std::get<application::Run>(application::Run::create(party));
    ASSERT_TRUE(run.enter(kTower));
    Game game(tower(), labels(), testChannel());
    game.attach(std::make_unique<SavedParty>(run),
                "rules",
                [setup](std::string_view)
                {
                    return std::optional{std::pair{setup, labels()}};
                });
    press(game, Action::Resume);
    ASSERT_EQ(game.run().state().phase, RunPhase::Battle);
    press(game, Action::Restart);
    press(game, Action::NewRun);
    EXPECT_EQ(game.room().phase(), application::RoomPhase::Menu);
    EXPECT_EQ(game.run().controllers(), (std::vector<std::size_t>{0, 1}));
    EXPECT_TRUE(has(game, Action::Host));
    EXPECT_FALSE(has(game, Action::Route));
}

TEST(Navigation, RestoredPartyCanRehostInBattleAndCancelWithoutReplacingTheRun)
{
    auto setup = tower();
    auto party = setup;
    party.seats = 2;
    party.controllers = {0, 1};
    auto run = std::get<application::Run>(application::Run::create(party));
    ASSERT_TRUE(run.enter(kTower));
    const auto& hero = run.battleState()->characters.at(1);
    ASSERT_TRUE(
        run.submit(battle::Play{hero.id, hero.hand.front().id, battle::EnemyId{1}}).accepted);
    ASSERT_EQ(run.battleState()->pending.size(), 1U);
    Game game(setup, labels(), testChannel());
    game.attach(std::make_unique<SavedParty>(run),
                "rules",
                [setup](std::string_view)
                {
                    return std::optional{std::pair{setup, labels()}};
                });
    press(game, Action::Resume);
    ASSERT_EQ(game.run().state().phase, RunPhase::Battle);
    ASSERT_EQ(game.run().controllers(), (std::vector<std::size_t>{0, 0}));
    const auto snapshot = *game.run().battleState();
    press(game, Action::Restart);
    press(game, Action::Rehost);
    EXPECT_EQ(game.room().phase(), application::RoomPhase::Hosting);
    EXPECT_FALSE(game.rotateHand(1));
    EXPECT_FALSE(has(game, Action::NewRun));
    press(game, Action::RoomBack);
    EXPECT_EQ(game.room().phase(), application::RoomPhase::Offline);
    EXPECT_TRUE(has(game, Action::SwitchSeat));
    EXPECT_TRUE(has(game, Action::Select));
    EXPECT_EQ(*game.run().battleState(), snapshot);
}
} // namespace
} // namespace milk::viewmodel

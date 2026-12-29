#include "Package.hpp"

#include "milk/application/Archive.hpp"
#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"
#include "milk/ports/Fields.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace milk::application
{
namespace
{
using namespace battle;
using Tower = milk::application::Run;

// 走正式规则包读写路径，等价于接收并安装房主发送的声明。
class HeroDeck : public testing::Test
{
protected:
    void SetUp() override
    {
        mPackage = game::bundle(MILK_CONTENT_DIR);
        auto loaded = game::loadBundle(mPackage, std::filesystem::temp_directory_path());
        ASSERT_TRUE(loaded);
        mSetup = std::move(loaded->first);
        ASSERT_EQ(mSetup.loadouts.size(), 5U);
    }

    RunSetup mSetup;
    std::string mPackage;
};

TEST_F(HeroDeck, FiveDifferentKitsUseAvatarInsteadOfSeatOrOwner)
{
    mSetup.seats = 5;
    mSetup.avatars = {4, 1, 3, 0, 2};
    mSetup.controllers = {0, 1, 0, 1, 0};
    auto run = std::get<Tower>(Tower::create(mSetup));
    std::set<std::string> names;
    std::set<CardId> instances;
    std::set<DefinitionId> signatures;
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        const auto avatar = mSetup.avatars[seat];
        const auto& kit = mSetup.loadouts[avatar];
        EXPECT_TRUE(names.insert(kit.name).second);
        EXPECT_EQ(kit.deck.size(), 25U);
        EXPECT_EQ(run.styles()[seat], kit.id);
        EXPECT_EQ(kit.avatar, avatar);
        EXPECT_EQ(std::ranges::count_if(kit.deck,
                                        [](DefinitionId id)
                                        {
                                            return id >= DefinitionId{400};
                                        }),
                  15);
        const auto key = static_cast<std::uint32_t>(avatar == 4 ? 441 : 402 + 10 * avatar);
        EXPECT_EQ(std::ranges::count(kit.deck, DefinitionId{key}), 6);
        const auto& deck = run.state(seat).deck;
        EXPECT_TRUE(std::ranges::equal(deck, kit.deck, {}, &BattleCard::definition));
        for (const auto& card : deck)
        {
            EXPECT_TRUE(instances.insert(card.id).second);
        }
        for (std::uint32_t index = 1; index <= 5; ++index)
        {
            const DefinitionId id{400U + 10U * static_cast<std::uint32_t>(avatar) + index};
            EXPECT_TRUE(signatures.insert(id).second);
            EXPECT_NE(std::ranges::find(kit.deck, id), kit.deck.end());
            EXPECT_NE(std::ranges::find(kit.rewards, id), kit.rewards.end());
        }
    }
    EXPECT_EQ(signatures.size(), 25U);
    ASSERT_TRUE(run.assign({1, 0, 1, 0, 1}));
    const auto snapshot = RunArchive::capture(run);
    auto restored = RunArchive::restore(mSetup, snapshot);
    ASSERT_TRUE(restored);
    EXPECT_EQ(runChecksum(*restored), runChecksum(run));
    auto wrong = mSetup;
    std::swap(wrong.loadouts[0], wrong.loadouts[1]);
    auto reordered = RunArchive::restore(wrong, snapshot);
    ASSERT_TRUE(reordered);
    EXPECT_EQ(reordered->styles(), run.styles());
    EXPECT_EQ(reordered->wallets(), run.wallets());
    wrong.loadouts.pop_back();
    EXPECT_FALSE(RunArchive::restore(wrong, snapshot));
}

TEST_F(HeroDeck, DuplicateAvatarReceivesIndependentInstancesAndKeepsItsPool)
{
    mSetup.seats = 2;
    mSetup.avatars = {2, 2};
    auto run = std::get<Tower>(Tower::create(mSetup));
    const auto& kit = mSetup.loadouts[2];
    const auto& left = run.state().deck;
    const auto& right = run.state(1).deck;
    ASSERT_EQ(left.size(), right.size());
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        EXPECT_EQ(left[i].definition, right[i].definition);
        EXPECT_EQ(left[i].definition, kit.deck[i]);
        EXPECT_NE(left[i].id, right[i].id);
    }
}

TEST_F(HeroDeck, FiveOpeningCardsAndTwentyRemainInThePile)
{
    for (std::size_t avatar = 0; avatar < 5; ++avatar)
    {
        mSetup.avatars = {avatar};
        auto run = std::get<Tower>(Tower::create(mSetup));
        ASSERT_TRUE(run.enter(12));
        const auto& hero = run.battleState()->characters.front();
        EXPECT_EQ(hero.hand.size(), 5U);
        EXPECT_EQ(hero.drawPile.size(), 20U);
    }
}

TEST_F(HeroDeck, SelectedStyleControlsDeckIncomeAndRewardPoolIndependentlyOfOrdering)
{
    auto alternate = mSetup.loadouts.front();
    alternate.id = 201;
    alternate.name = "水面余波";
    alternate.bonusGold = 0;
    alternate.deck.assign(25, DefinitionId{2});
    alternate.rewards = {DefinitionId{402}};
    mSetup.loadouts.insert(mSetup.loadouts.begin(), alternate);
    mSetup.avatars = {0};
    auto defaultRun = std::get<Tower>(Tower::create(mSetup));
    ASSERT_EQ(defaultRun.loadout(0)->id, 101U);
    EXPECT_EQ(defaultRun.balance(0), 25);
    mSetup.styles = {201};
    mSetup.energy = 5;
    auto run = std::get<Tower>(Tower::create(mSetup));
    EXPECT_EQ(run.balance(0), 20);
    ASSERT_TRUE(run.enter(12));
    for (int step = 0; step < 5 && run.state().phase == RunPhase::Battle; ++step)
    {
        const auto& actor = run.battleState()->characters.front();
        ASSERT_FALSE(actor.hand.empty());
        ASSERT_TRUE(run.submit(Play{actor.id, actor.hand.front().id, EnemyId{1}}).accepted);
    }
    EXPECT_EQ(run.state().rewards, (std::vector{DefinitionId{402}}));
    ASSERT_TRUE(run.reward(DefinitionId{402}));
    EXPECT_EQ(run.state().deck.size(), 26U);
    auto snapshot = RunArchive::capture(run);
    ASSERT_TRUE(RunArchive::restore(mSetup, snapshot));
    mSetup.styles = {102};
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(mSetup)));
    mSetup.styles = {101};
    mSetup.loadouts.front().id = 101;
    EXPECT_FALSE(std::holds_alternative<Tower>(Tower::create(mSetup)));
    EXPECT_FALSE(RunArchive::restore(mSetup, snapshot));
}

TEST_F(HeroDeck, PersonalRewardsAreDistinctAndSurviveRestore)
{
    for (std::size_t avatar = 0; avatar < mSetup.loadouts.size(); ++avatar)
    {
        SCOPED_TRACE(avatar);
        mSetup.avatars = {avatar};
        auto& kit = mSetup.loadouts[avatar];
        kit.deck.assign(5, DefinitionId{2});
        mSetup.energy = 5;
        auto run = std::get<Tower>(Tower::create(mSetup));
        ASSERT_TRUE(run.enter(12));
        while (run.state().phase == RunPhase::Battle)
        {
            const auto& hero = run.battleState()->characters.front();
            ASSERT_FALSE(hero.hand.empty());
            ASSERT_TRUE(run.submit(Play{hero.id, hero.hand.front().id, EnemyId{1}}).accepted);
        }
        const auto& offered = run.state().rewards;
        ASSERT_EQ(offered.size(), 3U);
        std::set<DefinitionId> seen;
        for (const auto id : offered)
        {
            EXPECT_TRUE(seen.insert(id).second);
            EXPECT_NE(std::ranges::find(kit.rewards, id), kit.rewards.end());
        }
        const auto snapshot = RunArchive::capture(run);
        auto restored = RunArchive::restore(mSetup, snapshot);
        ASSERT_TRUE(restored);
        EXPECT_EQ(restored->state().rewards, offered);
        ASSERT_TRUE(restored->reward(offered.front()));
        EXPECT_EQ(restored->state().deck.back().definition, offered.front());
        auto incompatible = mSetup;
        std::erase(incompatible.loadouts[avatar].rewards, offered.front());
        EXPECT_FALSE(RunArchive::restore(incompatible, snapshot));
    }
}

TEST_F(HeroDeck, UnselectedLoadoutsStillAffectRuleChecksAndRejectInvalidReferences)
{
    auto changed = mSetup;
    const auto original = rulesChecksum(mSetup);
    changed.loadouts.back().deck.pop_back();
    EXPECT_NE(rulesChecksum(changed), original);
    changed = mSetup;
    changed.loadouts.back().rewards.pop_back();
    EXPECT_NE(rulesChecksum(changed), original);
    changed.loadouts.back().deck.front() = DefinitionId{999999};
    EXPECT_EQ(std::get<Error>(Tower::create(changed)), Error::InvalidSetup);
    changed = mSetup;
    auto& rewards = changed.loadouts.back().rewards;
    rewards.push_back(rewards.front());
    EXPECT_EQ(std::get<Error>(Tower::create(changed)), Error::InvalidSetup);
    changed = mSetup;
    changed.loadouts.clear();
    auto legacy = std::get<Tower>(Tower::create(changed));
    EXPECT_TRUE(std::ranges::equal(legacy.state().deck, changed.deck, {}, &BattleCard::definition));
    EXPECT_TRUE(RunArchive::restore(changed, RunArchive::capture(legacy)));
}

TEST_F(HeroDeck, RejectsInvalidNamesAndRewardsInReceivedContent)
{
    std::string tower;
    std::vector<std::string> cards;
    std::uint32_t version = 0;
    ASSERT_TRUE(ports::unpack(mPackage, version, tower, cards));
    const auto reject = [&](const std::string& key, const std::string& replacement)
    {
        auto copy = tower;
        const auto pos = copy.find(key);
        ASSERT_NE(pos, copy.npos);
        copy.replace(pos, key.size(), replacement);
        EXPECT_FALSE(game::loadBundle(ports::pack(version, copy, cards),
                                      std::filesystem::temp_directory_path()));
    };
    reject("星夜巡守", "  ");
    reject("\"bonusGold\": 5", "\"bonusGold\": -1");
    reject("\"id\": 101", "\"id\": 102");
    reject("\"deck\": [401, 401,", "\"deck\": [401,");
    reject("\"capacity\": 3", "\"capacity\": 0");
    reject("\"rewards\": [401", "\"rewards\": [402");
    reject("\"deck\": [441", "\"deck\": [999999");
    reject("\"style\":", "\"foreign\":");
}
} // namespace
} // namespace milk::application

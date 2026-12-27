#include "milk/content/RuleCatalog.hpp"
#include "milk/core/Battle.hpp"
#include "milk/core/BattleTypes.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>

namespace milk::content
{
namespace
{
namespace fs = std::filesystem;
using namespace milk::battle;

constexpr DefinitionId kStrike{9};
constexpr std::string_view kBase = R"({
  "schemaVersion": 1,
  "cards": [{"id":9,"name":"点刺","cost":1,"steps":[{"type":"attack","amount":2}]}]
})";

std::string cardWith(std::string_view steps)
{
    return R"({"schemaVersion":1,"cards":[{"id":9,"name":"新牌","cost":1,"steps":[)" +
           std::string(steps) + "]}]}";
}

class CatalogTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // CTest 可并行启动独立进程，仅清理由当前用例成功创建的目录。
        std::random_device random;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const auto path = fs::temp_directory_path() / ("milktower-" + std::to_string(random()));
            if (fs::create_directory(path))
            {
                mRoot = path;
                return;
            }
        }
        FAIL() << "无法分配测试目录";
    }

    void TearDown() override
    {
        if (!mRoot.empty())
        {
            std::error_code error;
            fs::remove_all(mRoot, error);
            EXPECT_FALSE(error) << error.message();
        }
    }

    void writeFile(const fs::path& file, std::string_view content)
    {
        std::ofstream stream(mRoot / file, std::ios::binary);
        stream << content;
        stream.close();
        ASSERT_TRUE(stream.good());
    }

    fs::path mRoot;
    CatalogLoader mLoader;
};

TEST_F(CatalogTest, RequiresADirectoryWithTopLevelJsonFiles)
{
    ASSERT_FALSE(mLoader.current());
    EXPECT_TRUE(mLoader.reload(mRoot / "missing"));
    EXPECT_TRUE(mLoader.reload(mRoot));
    fs::create_directory(mRoot / "nested");
    writeFile("nested/hidden.json", kBase);
    writeFile("cards.txt", kBase);
    EXPECT_TRUE(mLoader.reload(mRoot));
    EXPECT_TRUE(mLoader.reload(mRoot / "cards.txt"));
    EXPECT_FALSE(mLoader.current());
}

TEST_F(CatalogTest, OrdersByDefinitionIdAndCompilesLocalReferences)
{
    writeFile("a.json", kBase);
    writeFile("b.json", R"({
      "schemaVersion":1,
      "cards":[{"id":3,"name":"连击","cost":0,"priority":-2,"steps":[
        {"type":"draw","count":1},
        {"type":"attack","id":"strike","target":"allEnemies","amount":2,"hits":5},
        {"type":"drain","from":"strike"},
        {"type":"killReward","from":"strike","amount":2},
        {"type":"heal","amount":3},
        {"type":"gainEnergy","amount":4,"team":true},
        {"type":"shield","count":1}
      ]}]
    })");
    ASSERT_FALSE(mLoader.reload(mRoot));
    const auto catalog = mLoader.current();
    ASSERT_NE(catalog, nullptr);
    ASSERT_EQ(catalog->cards().size(), 2U);
    const auto& card = catalog->cards().front();
    EXPECT_EQ(card.id, DefinitionId{3});
    EXPECT_EQ(catalog->cards().back().id, kStrike);
    EXPECT_EQ(catalog->name(card.id), "连击");
    EXPECT_EQ(catalog->find(DefinitionId{4}), nullptr);
    EXPECT_TRUE(catalog->name(DefinitionId{4}).empty());
    EXPECT_TRUE(catalog->requiresTarget(kStrike));
    EXPECT_FALSE(catalog->requiresTarget(card.id));
    EXPECT_EQ(card.cost, 0);
    EXPECT_EQ(card.priority, -2);
    ASSERT_EQ(card.steps.size(), 7U);
    EXPECT_EQ(std::get<Draw>(card.steps[0]).count, 1);
    const auto& attack = std::get<Attack>(card.steps[1]);
    EXPECT_EQ(attack.target, Target::AllEnemies);
    EXPECT_EQ(attack.hits, 5);
    EXPECT_EQ(attack.amount, 2);
    EXPECT_EQ(std::get<Drain>(card.steps[2]).attackIndex, 1U);
    EXPECT_EQ(std::get<KillReward>(card.steps[3]).attackIndex, 1U);
    EXPECT_EQ(std::get<KillReward>(card.steps[3]).amount, 2);
    EXPECT_EQ(std::get<Heal>(card.steps[4]).amount, 3);
    EXPECT_EQ(std::get<GainEnergy>(card.steps[5]).amount, 4);
    EXPECT_TRUE(std::get<GainEnergy>(card.steps[5]).isTeam);
    EXPECT_EQ(std::get<Shield>(card.steps[6]).count, 1);
}

TEST_F(CatalogTest, AddsAndReplacesFilesWithoutChangingExistingBattles)
{
    writeFile("base.json", kBase);
    ASSERT_FALSE(mLoader.reload(mRoot));
    const auto original = mLoader.current();
    ASSERT_NE(original, nullptr);
    Character hero{CharacterId{1}};
    hero.hand = {{CardId{8}, kStrike}};
    const Enemy enemy{EnemyId{1}};
    auto start = [&](const RuleCatalog& catalog)
    {
        return std::get<Battle>(Battle::create({catalog.cards(), {hero}, {enemy}}));
    };
    Battle running = start(*original);
    writeFile("base.json", cardWith(R"({"type":"attack","amount":7})"));
    writeFile("extra.json", R"({"schemaVersion":1,"cards":[
        {"id":10,"name":"闪避","cost":0,"steps":[{"type":"shield","count":1}]}
    ]})");
    ASSERT_FALSE(mLoader.reload(mRoot));
    const auto latest = mLoader.current();
    ASSERT_NE(latest, nullptr);
    EXPECT_EQ(latest->cards().size(), 2U);
    EXPECT_EQ(latest->name(DefinitionId{10}), "闪避");
    EXPECT_EQ(original->cards().size(), 1U);
    EXPECT_EQ(original->name(kStrike), "点刺");
    ASSERT_NE(latest->find(kStrike), nullptr);
    EXPECT_EQ(latest->find(kStrike)->priority, 0);
    Battle fresh = start(*latest);
    const Play play{hero.id, CardId{8}, enemy.id};
    ASSERT_EQ(running.submit(play).error, Error::None);
    ASSERT_EQ(fresh.submit(play).error, Error::None);
    EXPECT_EQ(running.state().enemies[0].body.health, 18);
    EXPECT_EQ(fresh.state().enemies[0].body.health, 13);
    ASSERT_TRUE(fs::remove(mRoot / "extra.json"));
    ASSERT_FALSE(mLoader.reload(mRoot));
    EXPECT_EQ(mLoader.current()->find(DefinitionId{10}), nullptr);
    EXPECT_EQ(latest->name(DefinitionId{10}), "闪避");
}

TEST_F(CatalogTest, RejectsDuplicateDefinitionsWithoutPublishingPartialChanges)
{
    writeFile("a.json", kBase);
    ASSERT_FALSE(mLoader.reload(mRoot));
    const auto original = mLoader.current();
    writeFile("a.json", cardWith(R"({"type":"heal","amount":2})"));
    writeFile("b.json", kBase);
    const auto error = mLoader.reload(mRoot);
    ASSERT_TRUE(error);
    EXPECT_FALSE(error->file.empty());
    EXPECT_FALSE(error->message.empty());
    ASSERT_NE(original, nullptr);
    EXPECT_EQ(mLoader.current(), original);
    EXPECT_EQ(original->name(kStrike), "点刺");
}

TEST_F(CatalogTest, RejectsInvalidSchemaAndNumericCoercions)
{
    for (
        const auto* document :
        {"{",
         R"({"schemaVersion":2,"cards":[{"id":1,"name":"X","cost":0,
                 "steps":[{"type":"heal","amount":2}]}]})",
         R"({"schemaVersion":1,"cards":[{"id":4294967297,"name":"X","cost":0,
                 "steps":[{"type":"heal","amount":2}]}]})",
         R"({"schemaVersion":1,"cards":[{"id":1,"name":"X","cost":-1,
                 "steps":[{"type":"heal","amount":2}]}]})",
         R"({"schemaVersion":1,"cards":[{"id":1,"cost":0,"steps":[{"type":"heal","amount":2}]}]})"})
    {
        SCOPED_TRACE(document);
        writeFile("bad.json", document);
        const auto error = mLoader.reload(mRoot);
        ASSERT_TRUE(error);
        EXPECT_EQ(error->file.filename(), "bad.json");
        EXPECT_FALSE(error->message.empty());
        EXPECT_FALSE(mLoader.current());
    }
}

TEST_F(CatalogTest, CannotReferenceAnotherCardsAttack)
{
    writeFile("scope.json", R"({
      "schemaVersion":1,
      "cards":[
        {"id":1,"name":"A","cost":0,"steps":[{"type":"attack","id":"a","amount":2}]},
        {"id":2,"name":"B","cost":1,"steps":[{"type":"drain","from":"a"}]}
      ]
    })");
    const auto error = mLoader.reload(mRoot);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->file.filename(), "scope.json");
    EXPECT_NE(error->field.find("steps"), std::string::npos);
    EXPECT_FALSE(mLoader.current());
}

TEST_F(CatalogTest, RejectsDuplicateKeysAndOverBudgetDeclarations)
{
    writeFile("base.json", kBase);
    ASSERT_FALSE(mLoader.reload(mRoot));
    const auto old = mLoader.current();
    const auto reject = [&](const std::string& bytes)
    {
        writeFile("base.json", bytes);
        const auto error = mLoader.reload(mRoot);
        ASSERT_TRUE(error);
        EXPECT_EQ(error->file.filename(), "base.json");
        EXPECT_EQ(mLoader.current(), old);
    };
    reject(cardWith(R"({"type":"attack","amount":2,"am\u006funt":3})"));
    reject(cardWith(R"({"type":"attack","amount":2,"hits":65})"));
    reject(std::string(kBase) + '\0' + "trailing");
    reject(std::string(1024 * 1024 + 1, ' '));
    reject(std::string(50, '[') + std::string(50, ']'));
    std::string steps;
    for (int count = 0; count < 5; ++count)
    {
        if (!steps.empty())
        {
            steps += ',';
        }
        steps += R"({"type":"attack","amount":2,"hits":64})";
    }
    reject(cardWith(steps));
}

TEST_F(CatalogTest, RejectsUnsupportedStepsAndInvalidReferences)
{
    for (const auto* steps :
         {"",
          R"({"type":"custom"})",
          R"({"type":"attack","amount":1,"target":"random"})",
          R"({"type":"attack","amount":2,"hit":3})",
          R"({"type":"shield","count":0})",
          R"({"type":"attack","amount":1.5})",
          R"({"type":"attack","amount":2147483648})",
          R"({"type":"gainEnergy","amount":2,"team":1})",
          R"({"type":"draw","count":"1"})",
          R"({"type":"heal","id":"a","amount":2},{"type":"drain","from":"a"})",
          R"({"type":"drain","from":"later"},{"type":"attack","id":"later","amount":2})",
          R"({"type":"killReward","from":"missing","amount":2})",
          R"({"type":"attack","id":"a","amount":1},{"type":"attack","id":"a","amount":3})"})
    {
        SCOPED_TRACE(steps);
        writeFile("broken.json", cardWith(steps));
        const auto error = mLoader.reload(mRoot);
        ASSERT_TRUE(error);
        EXPECT_EQ(error->file.filename(), "broken.json");
        EXPECT_NE(error->field.find("steps"), std::string::npos);
        EXPECT_FALSE(error->message.empty());
        EXPECT_FALSE(mLoader.current());
    }
}

TEST_F(CatalogTest, RandomEnemyCompilesWithoutAPlayerSelectedTarget)
{
    writeFile("random.json",
              cardWith(R"({"type":"attack","amount":1,"target":"randomEnemy","hits":3})"));
    ASSERT_FALSE(mLoader.reload(mRoot));
    const auto catalog = mLoader.current();
    ASSERT_NE(catalog, nullptr);
    EXPECT_FALSE(catalog->requiresTarget(kStrike));
    const auto* card = catalog->find(kStrike);
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(std::get<Attack>(card->steps.at(0)).target, Target::RandomEnemy);
}

TEST_F(CatalogTest, ExpandsBoundedResultsAndRunsWithNoNewCppEffects)
{
    writeFile("abilities.json", R"({
        "schemaVersion":1,"cards":[{
          "id":9,"cost":0,"name":"双生草","kind":"relic","targetLoss":"retarget",
          "steps":[
            {"type":"shield","count":1,"phase":"immediate"},
            {"type":"repeat","count":2,"steps":[
              {"type":"attack","id":"hit","amount":2,"hits":2,"phase":"delayed",
               "source":"requireAlive","batch":"combined","order":[3,2]},
              {"type":"heal","amount":2,"when":{"type":"damaged","from":"hit"}}
            ]}
          ]
        }]
    })");
    const auto error = mLoader.reload(mRoot);
    ASSERT_FALSE(error) << (error ? error->message : "");
    const auto& ability = *mLoader.current()->find(kStrike);
    EXPECT_EQ(ability.kind, ActionKind::Relic);
    EXPECT_EQ(ability.targetLoss, TargetLoss::Retarget);
    ASSERT_EQ(ability.rules.size(), 5U);
    EXPECT_EQ(ability.rules[2].from, 1U);
    EXPECT_EQ(ability.rules[4].from, 3U);
    EXPECT_EQ(std::get<Attack>(ability.steps[3]).batch, BatchMode::Combined);
    Character hero{CharacterId{1}};
    hero.body.health = 10;
    hero.energy = 0;
    hero.drawPile = {{CardId{12}, kStrike}};
    Battle battle = std::get<Battle>(Battle::create({{ability}, {hero}, {Enemy{EnemyId{2}}}}));
    ASSERT_TRUE(battle.submit(Play{hero.id, CardId{12}, EnemyId{2}}).accepted);
    EXPECT_EQ(battle.state().characters.front().body.health, 14);
    EXPECT_EQ(battle.state().characters.front().body.shields, 1);
    EXPECT_EQ(battle.state().characters.front().exhausted.size(), 1U);
    EXPECT_EQ(battle.state().enemies.front().body.health, 12);
}

TEST_F(CatalogTest, RejectsEscapedReferencesAndIncompatibleStepPhases)
{
    writeFile("base.json", kBase);
    ASSERT_FALSE(mLoader.reload(mRoot));
    const auto current = mLoader.current();
    for (
        const auto* steps :
        {R"({"type":"repeat","count":0,"steps":[{"type":"heal","amount":1}]})",
         R"({"type":"repeat","count":16,"steps":[{"type":"repeat","count":5,"steps":[{"type":"draw","count":1}]}]})",
         R"({"type":"repeat","count":5,"steps":[{"type":"attack","amount":1,"hits":64}]})",
         R"({"type":"repeat","count":2,"steps":[{"type":"attack","id":"a","amount":1}]},{"type":"drain","from":"a"})",
         R"({"type":"attack","amount":1,"phase":"immediate"})",
         R"({"type":"heal","amount":1,"phase":"delayed"},{"type":"draw","count":1,"phase":"immediate"})",
         R"({"type":"attack","amount":1,"source":"unknown"})",
         R"({"type":"attack","amount":1,"batch":"unsupported"})",
         R"({"type":"attack","amount":1,"order":[2,2]})",
         R"({"type":"attack","amount":1,"order":[-1]})",
         R"({"type":"heal","amount":1,"when":{"type":"killed","from":"future"}})",
         R"({"type":"shield","count":1,"id":"a"},{"type":"draw","count":2,"when":{"type":"damaged","from":"a"}})",
         R"({"type":"attack","amount":2,"when":{"type":"wounded","from":"a"}})"})
    {
        SCOPED_TRACE(steps);
        writeFile("base.json", cardWith(steps));
        const auto error = mLoader.reload(mRoot);
        ASSERT_TRUE(error);
        EXPECT_NE(error->field.find("steps"), std::string::npos);
        EXPECT_EQ(current, mLoader.current());
    }
}
} // namespace
} // namespace milk::content

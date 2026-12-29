#include "milk/application/Archive.hpp"
#include "Stage.hpp"
#include "milk/ports/Fields.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace milk::battle
{
using ports::Fields;

void serialize(Fields& f, ReactionRule& v)
{
    f(v.kind, v.priority, v.remaining, v.amount, v.stage, v.condition, v.effect);
}
void serialize(Fields& f, Fighter& v)
{
    f(v.health,
      v.maxHealth,
      v.defense,
      v.block,
      v.shields,
      v.counterDamage,
      v.deathDamage,
      v.reviveHealth,
      v.reactions);
}
void serialize(Fields& f, Enemy& v)
{
    f(v.id, v.body, v.attack);
    if (f.version() >= 3)
    {
        f(v.species, v.rainShield);
    }
}
void serialize(Fields& f, BattleCard& v)
{
    f(v.id, v.definition);
}
void serialize(Fields& f, Character& v)
{
    f(v.id,
      v.body,
      v.energy,
      v.energyPerTurn,
      v.hand,
      v.drawPile,
      v.discard,
      v.hasEnded,
      v.hasSkipped,
      v.handSize,
      v.shuffleState,
      v.exhausted);
    if (f.version() >= 3)
    {
        f(v.attackBonus);
    }
}
void serialize(Fields& f, StepResult& v)
{
    f(v.status, v.healthLoss, v.kills, v.healthRestored, v.drawnCards);
}
void serialize(Fields& f, PendingAction& v)
{
    f(v.id, v.source, v.card, v.target, v.reservedCost, v.results, v.hasAppliedEffect);
}
} // namespace milk::battle

namespace milk::application
{
using ports::Fields;
using ports::pack;
using ports::unpack;
void serialize(Fields& f, NodeId& v)
{
    f(v.value);
}
void serialize(Fields& f, VotePolicy& v)
{
    f(v.method, v.unit, v.tie, v.weights);
}
void serialize(Fields& f, NodeOption& v)
{
    f(v.id,
      v.name,
      v.price,
      v.owner,
      v.stock,
      v.card,
      v.heal,
      v.gold,
      v.minCharacters,
      v.minParticipants,
      v.next);
}
void serialize(Fields& f, Encounter& v)
{
    f(v.id, v.enemies, v.minCharacters, v.maxHealthPercent);
}
void serialize(Fields& f, ScaleRule& v)
{
    f(v.characters, v.healthPercent, v.attackPercent, v.enemyLimit, v.rewardCount);
}
void serialize(Fields& f, RefreshPolicy& v)
{
    f(v.price, v.owner, v.limit);
}
void serialize(Fields& f, StoryStep& v)
{
    f(v.id, v.name, v.options, v.decision);
}
void serialize(Fields& f, Node& v)
{
    f(v.id,
      v.name,
      v.kind,
      v.next,
      v.enemies,
      v.heal,
      v.encounters,
      v.scale,
      v.seed,
      v.encounterState,
      v.encounterId,
      v.revealed,
      v.options,
      v.decision,
      v.offerCount,
      v.refresh,
      v.refreshCount,
      v.offerPool,
      v.branches,
      v.storyStep);
}
void serialize(Fields& f, GenerationReport& v)
{
    f(v.chapter,
      v.templateId,
      v.algorithm,
      v.seed,
      v.startingCharacters,
      v.attempts,
      v.selectedAttempt,
      v.missedPreferences,
      v.mapState,
      v.failure);
}
void serialize(Fields& f, GoldChange& v)
{
    f(v.player, v.amount, v.balance, v.reason);
}

void serialize(Fields& f, RunState& v)
{
    f(v.phase,
      v.health,
      v.maxHealth,
      v.deck,
      v.path,
      v.choices,
      v.rewards,
      v.rewardConfirmed,
      v.rewardChoice,
      v.rewardState,
      v.gold,
      v.routeVote,
      v.option,
      v.confirmed);
    if (f.version() >= 3)
    {
        auto& inv = v.inventory;
        f(inv.weapon, inv.bag, inv.treasures, inv.removed);
    }
}
namespace
{
// 固定编号分区，空值仅表示删除。新增实体和删除操作均需随批次原子生效。
constexpr std::uint32_t kHeader = 1, kMap = 2, kBattle = 3, kSeats = 100, kHeroes = 1000,
                        kEnemies = 2000;
constexpr std::uint32_t kSchema = 2, kCampaignSchema = 3, kCampaign = 4;

bool campaign(const RunSetup& setup)
{
    return setup.economy.enabled || setup.world.floors > 1;
}
template <class T>
std::string record(unsigned version, T item)
{
    Fields fields;
    fields.version(version);
    fields(item);
    return fields.take();
}
template <class T>
bool loadRecord(unsigned version, std::string_view source, T& item)
{
    Fields fields(source);
    fields.version(version);
    fields(item);
    return fields.done();
}
std::string_view get(const Records& blocks, std::uint32_t key)
{
    auto it = blocks.find(key);
    return it == blocks.end() ? std::string_view{} : it->second;
}
bool matchesLoadout(const RunSetup& setup, std::size_t seat, const RunState& player)
{
    if (setup.loadouts.empty())
    {
        return true;
    }
    // 旧包只允许追加。新版由 validEconomy 同时复核剩余实例与移除记录。
    const auto& kit = *selectedLoadout(setup, seat);
    if (!setup.economy.enabled && player.deck.size() < kit.deck.size())
    {
        return false;
    }
    for (std::size_t i = 0; !setup.economy.enabled && i < kit.deck.size(); ++i)
    {
        const auto& card = player.deck[i];
        if (card.definition != kit.deck[i] ||
            static_cast<std::size_t>(card.id) != i * setup.seats + seat + 1)
        {
            return false;
        }
    }
    std::set<battle::DefinitionId> seen;
    for (const auto id : player.rewards)
    {
        if (!seen.insert(id).second || std::ranges::find(kit.rewards, id) == kit.rewards.end())
        {
            return false;
        }
    }
    return true;
}

bool validPlayers(const Run& run, const RunSetup& setup)
{
    std::set<battle::CardId> ids;
    const auto known = [&](battle::DefinitionId id)
    {
        return std::ranges::find(setup.cards, id, &battle::CardDefinition::id) != setup.cards.end();
    };
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        const auto& p = run.state(seat);
        if (p.phase < RunPhase::Map || p.phase > RunPhase::Story || p.phase != run.state().phase ||
            p.path != run.state().path || p.choices != run.state().choices ||
            p.maxHealth != setup.maxHealth || p.health < 0 || p.health > p.maxHealth ||
            p.deck.empty() || p.gold < 0 || !std::ranges::all_of(p.rewards, known) ||
            (p.rewardChoice && !known(*p.rewardChoice)))
        {
            return false;
        }
        if ((p.routeVote && (p.phase != RunPhase::Map ||
                             std::ranges::find(p.choices, *p.routeVote) == p.choices.end())) ||
            (p.rewardChoice &&
             (!p.rewardConfirmed ||
              std::ranges::find(p.rewards, *p.rewardChoice) == p.rewards.end())) ||
            (p.rewardConfirmed && p.phase != RunPhase::Reward) || (p.confirmed && !p.option))
        {
            return false;
        }
        if (p.option)
        {
            if ((p.phase != RunPhase::Shop && p.phase != RunPhase::Story) || p.path.empty())
            {
                return false;
            }
            const auto* node = run.findNode(p.path.back());
            if (!node ||
                (*p.option && std::ranges::find(node->options, *p.option, &NodeOption::id) ==
                                  node->options.end()))
            {
                return false;
            }
        }
        for (const auto& card : p.deck)
        {
            if (!known(card.definition) || !ids.insert(card.id).second)
            {
                return false;
            }
        }
    }
    return true;
}
bool validMap(const Run& run, const RunSetup& setup)
{
    std::set<NodeId> ids;
    for (const auto& node : run.nodes())
    {
        if (node.kind < NodeKind::Battle ||
            node.kind > (campaign(setup) ? NodeKind::Treasure : NodeKind::Story) ||
            !ids.insert(node.id).second || node.enemies.size() > 2 || node.heal < 0 ||
            std::ranges::find(setup.nodes, node.id, &Node::id) == setup.nodes.end())
        {
            return false;
        }
        for (const auto& option : node.options)
        {
            if (option.price < 0 || option.heal < 0 ||
                (option.card &&
                 std::ranges::find(setup.cards, *option.card, &battle::CardDefinition::id) ==
                     setup.cards.end()))
            {
                return false;
            }
        }
    }
    for (const auto& node : run.nodes())
    {
        const auto& allowed = std::ranges::find(setup.nodes, node.id, &Node::id)->next;
        std::set<NodeId> reached;
        if (node.next.empty() != allowed.empty())
        {
            return false;
        }
        for (auto next : node.next)
        {
            if (!ids.contains(next) || !reached.insert(next).second ||
                std::ranges::find(allowed, next) == allowed.end())
            {
                return false;
            }
        }
    }
    const auto& team = run.state();
    const auto* allowed = &setup.entries;
    std::set<NodeId> visited;
    for (auto id : team.path)
    {
        const auto* node = run.findNode(id);
        if (!node || !node->revealed || !visited.insert(id).second ||
            std::ranges::find(*allowed, id) == allowed->end())
        {
            return false;
        }
        allowed = &node->next;
    }
    std::set<NodeId> all(setup.entries.begin(), setup.entries.end());
    auto queue = setup.entries;
    while (!queue.empty())
    {
        const auto* location = run.findNode(queue.back());
        queue.pop_back();
        if (!location)
        {
            return false;
        }
        for (auto next : location->next)
        {
            if (all.insert(next).second)
            {
                queue.push_back(next);
            }
        }
    }
    if (all != ids)
    {
        return false;
    }
    if (team.phase == RunPhase::Map)
    {
        return team.choices == *allowed;
    }
    if (team.path.empty())
    {
        return false;
    }
    auto type = run.findNode(team.path.back())->kind;
    if (team.phase == RunPhase::Shop)
    {
        return type == NodeKind::Shop;
    }
    if (team.phase == RunPhase::Story)
    {
        return type == NodeKind::Story;
    }
    return type == NodeKind::Battle || type == NodeKind::Boss;
}
bool readBattle(const Records& records, const Run& run, battle::BattleState& b, unsigned version)
{
    std::size_t enemies = 0;
    if (!unpack(get(records, kBattle),
                enemies,
                b.pending,
                b.firstSeat,
                b.phase,
                b.outcome,
                b.turn,
                b.round,
                b.nextAction,
                b.window,
                b.targetState) ||
        !enemies || enemies > 2 || run.state().path.empty())
    {
        return false;
    }
    b.characters.resize(run.seats());
    b.enemies.resize(enemies);
    for (std::size_t i = 0; i < enemies; ++i)
    {
        if (!loadRecord(version, get(records, kEnemies + i), b.enemies[i]) ||
            b.enemies[i].species < battle::Species::Mushroom ||
            b.enemies[i].species > battle::Species::Lantern)
        {
            return false;
        }
    }
    if (version == 2)
    {
        const auto* node = run.findNode(run.state().path.back());
        if (!node || node->enemies.size() != enemies)
        {
            return false;
        }
        for (std::size_t i = 0; i < enemies; ++i)
        {
            b.enemies[i].species = node->enemies[i].species;
        }
    }
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        auto& h = b.characters[seat];
        if (!loadRecord(version, get(records, kHeroes + seat), h) ||
            (run.state().phase == RunPhase::Battle && h.attackBonus != run.attackBonus(seat)) ||
            static_cast<std::size_t>(h.id) != seat + 1 || run.state(seat).health != h.body.health)
        {
            return false;
        }
        auto deck = run.state(seat).deck;
        auto actual = h.hand;
        for (const auto* pile : {&h.drawPile, &h.discard, &h.exhausted})
        {
            actual.insert(actual.end(), pile->begin(), pile->end());
        }
        for (const auto& a : b.pending)
        {
            if (a.source == h.id)
            {
                actual.push_back(a.card);
            }
        }
        std::ranges::sort(deck, {}, &battle::BattleCard::id);
        std::ranges::sort(actual, {}, &battle::BattleCard::id);
        if (actual != deck)
        {
            return false;
        }
    }
    return (run.state().phase == RunPhase::Battle) == (b.phase != battle::Phase::Finished);
}
} // namespace

Records RunArchive::capture(const Run& run)
{
    const auto& setup = run.mSetup;
    Records data;
    const auto schema = campaign(setup) ? kCampaignSchema : kSchema;
    if (schema == kCampaignSchema)
    {
        data[kCampaign] = pack(setup.floor,
                               run.mCompleted,
                               setup.styles,
                               run.mWallets,
                               run.mPlayerIds,
                               run.mLedger);
    }
    data[kHeader] = pack(schema,
                         run.mGeneration,
                         setup.controllers,
                         setup.avatars,
                         run.mControlVersion,
                         run.mTeamGold,
                         run.mConflict);
    data[kMap] = record(schema, setup.nodes);
    for (std::size_t seat = 0; seat < run.seats(); ++seat)
    {
        data[kSeats + seat] = record(schema, run.state(seat));
    }
    if (const auto* b = run.battleState())
    {
        data[kBattle] = pack(b->enemies.size(),
                             b->pending,
                             b->firstSeat,
                             b->phase,
                             b->outcome,
                             b->turn,
                             b->round,
                             b->nextAction,
                             b->window,
                             b->targetState);
        for (std::size_t i = 0; i < b->characters.size(); ++i)
        {
            data[kHeroes + i] = record(schema, b->characters[i]);
        }
        for (std::size_t i = 0; i < b->enemies.size(); ++i)
        {
            data[kEnemies + i] = record(schema, b->enemies[i]);
        }
    }
    return data;
}

std::string RunArchive::encode(const Records& current, const Records& baseline)
{
    Fields fields;
    std::vector<std::uint32_t> keys;
    std::vector<std::string> values;
    for (const auto& [key, value] : current)
    {
        if (value != get(baseline, key))
        {
            keys.push_back(key);
            values.push_back(value);
        }
    }
    for (const auto& [key, value] : baseline)
    {
        if (!current.contains(key))
        {
            keys.push_back(key);
            values.emplace_back();
        }
    }
    fields(keys, values);
    return fields.take();
}
bool RunArchive::merge(Records& baseline, std::string_view change)
{
    std::vector<std::uint32_t> keys;
    std::vector<std::string> values;
    if (!unpack(change, keys, values) || keys.size() != values.size() || keys.size() > 1024)
    {
        return false;
    }
    std::set<std::uint32_t> seen;
    auto candidate = baseline;
    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        if (!seen.insert(keys[i]).second)
        {
            return false;
        }
        if (values[i].empty())
        {
            candidate.erase(keys[i]);
        }
        else
        {
            candidate[keys[i]] = std::move(values[i]);
        }
    }
    baseline.swap(candidate);
    return true;
}
bool RunArchive::legacy(const Records& records)
{
    const auto header = get(records, kHeader);
    return header.size() >= 4 && header.substr(0, 4) == pack(std::uint32_t{1});
}
std::optional<Run> RunArchive::restore(RunSetup rules, const Records& records)
{
    // 旧战斗没有随机选敌步骤。只在私有副本补全独立流，源检查点和其他随机流保持原值。
    if (legacy(records))
    {
        auto migrated = records;
        migrated.at(kHeader).replace(0, 4, pack(kSchema));
        if (migrated.contains(kBattle))
        {
            migrated.at(kBattle) += pack(std::uint64_t{0});
        }
        return restore(std::move(rules), migrated);
    }
    std::uint32_t schema = 0;
    GenerationReport gen;
    std::uint64_t epoch = 0;
    int team = 0;
    bool conflict = false;
    if (!unpack(get(records, kHeader),
                schema,
                gen,
                rules.controllers,
                rules.avatars,
                epoch,
                team,
                conflict) ||
        schema != (campaign(rules) ? kCampaignSchema : kSchema) || !epoch || team < 0 ||
        !gen.startingCharacters || gen.startingCharacters > rules.mode.maxCharacters ||
        gen.startingCharacters < rules.mode.minCharacters ||
        rules.controllers.size() != gen.startingCharacters ||
        rules.avatars.size() != gen.startingCharacters || gen.algorithm != rules.stage.algorithm)
    {
        return {};
    }
    for (auto avatar : rules.avatars)
    {
        if (avatar >= rules.mode.avatarCount)
        {
            return {};
        }
    }
    for (auto owner : rules.controllers)
    {
        if (owner >= rules.mode.maxParticipants)
        {
            return {};
        }
    }
    rules.seats = gen.startingCharacters;
    rules.seed = gen.seed;
    std::vector<int> wallets;
    std::vector<std::size_t> players;
    std::vector<GoldChange> ledger;
    std::uint64_t completed = 0;
    if (campaign(rules))
    {
        if (!unpack(get(records, kCampaign),
                    rules.floor,
                    completed,
                    rules.styles,
                    wallets,
                    players,
                    ledger) ||
            !rules.floor || rules.floor > rules.world.floors || !validateStyles(rules))
        {
            return {};
        }
        rules.templateNodes = rules.nodes;
    }
    if (!Run::validLoadouts(rules))
    {
        return {};
    }
    Run run(std::move(rules));
    auto& setup = run.mSetup;
    run.mGeneration = gen;
    run.mControlVersion = epoch;
    run.mTeamGold = team;
    run.mConflict = conflict;
    if (campaign(setup))
    {
        run.mCompleted = completed;
        run.mPlayerIds = std::move(players);
        run.mWallets = std::move(wallets);
        run.mLedger = std::move(ledger);
    }
    auto original = setup;
    if (!loadRecord(schema, get(records, kMap), setup.nodes) ||
        setup.nodes.size() != original.nodes.size())
    {
        return {};
    }
    if (setup.world.floors > 1)
    {
        // 用原模板复核不可变拓扑。揭示过的敌群、库存、抽取游标一律从记录恢复。
        auto expected = original;
        GenerationReport generated;
        if (!stage::generate(expected, generated))
        {
            return {};
        }
        for (const auto& node : setup.nodes)
        {
            auto source = std::ranges::find(expected.nodes, node.id, &Node::id);
            if (source == expected.nodes.end() || source->kind != node.kind ||
                source->next != node.next || source->seed != node.seed)
            {
                return {};
            }
        }
    }
    if (!campaign(setup))
    {
        // 旧记录中没有种类字段，沿用原始规则包在节点加载时的外观关联。
        for (auto& node : setup.nodes)
        {
            auto source = std::ranges::find(original.nodes, node.id, &Node::id);
            if (source == original.nodes.end())
            {
                return {};
            }
            const auto copySpecies = [](auto& to, const auto& from)
            {
                for (std::size_t i = 0; i < std::min(to.size(), from.size()); ++i)
                {
                    to[i].species = from[i].species;
                }
            };
            if (source->encounters.empty())
            {
                copySpecies(node.enemies, source->enemies);
            }
            else
            {
                copySpecies(node.enemies, source->encounters.front().enemies);
                for (std::size_t i = 0;
                     i < std::min(node.encounters.size(), source->encounters.size());
                     ++i)
                {
                    copySpecies(node.encounters[i].enemies, source->encounters[i].enemies);
                }
            }
        }
    }
    for (std::size_t i = 0; i < setup.seats; ++i)
    {
        if (!loadRecord(schema, get(records, kSeats + i), run.mStates[i]) ||
            !matchesLoadout(setup, i, run.mStates[i]))
        {
            return {};
        }
    }
    if (!validPlayers(run, setup) || !validMap(run, original) || !run.validEconomy())
    {
        return {};
    }
    const auto phase = run.state().phase;
    const auto finished = run.state().path.size() - (phase == RunPhase::Map ? 0 : 1);
    if (campaign(setup))
    {
        if (completed != (setup.floor - 1) * setup.stage.floors.size() + finished)
        {
            return {};
        }
    }
    else
    {
        run.mCompleted = finished;
    }
    if (phase == RunPhase::Battle || phase == RunPhase::Reward || phase == RunPhase::Victory ||
        phase == RunPhase::Defeat)
    {
        battle::BattleState state;
        if (!readBattle(records, run, state, schema))
        {
            return {};
        }
        auto restored = battle::Battle::restore(setup.cards, std::move(state));
        if (!std::holds_alternative<battle::Battle>(restored))
        {
            return {};
        }
        run.mBattle = std::get<battle::Battle>(std::move(restored));
    }
    if (capture(run) != records)
    {
        return {};
    }
    return run;
}
} // namespace milk::application

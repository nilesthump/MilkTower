#include "Decision.hpp"

#include "milk/application/Economy.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace milk::application
{
namespace
{
bool validVotes(const VotePolicy& policy, const Mode& mode)
{
    const auto subjects =
        policy.unit == VoteUnit::Participant ? mode.maxParticipants : mode.maxCharacters;
    return (policy.method == VoteMethod::Host || policy.method == VoteMethod::Plurality ||
            policy.method == VoteMethod::Unanimous) &&
           (policy.unit == VoteUnit::Participant || policy.unit == VoteUnit::Character) &&
           (policy.tie == TieBreak::Host || policy.tie == TieBreak::LowestId) &&
           (policy.weights.empty() ||
            (policy.weights.size() == subjects && policy.weights.front() > 0));
}

bool validOwners(const std::vector<std::size_t>& owners, const RunSetup& setup, bool takeover)
{
    if (owners.size() != setup.seats || owners.empty() ||
        std::ranges::max(owners) >= setup.mode.maxParticipants)
    {
        return false;
    }
    const std::set<std::size_t> unique(owners.begin(), owners.end());
    if (unique.size() == 1)
    {
        return takeover || setup.mode.minParticipants == 1;
    }
    if (unique.size() < setup.mode.minParticipants)
    {
        return false;
    }
    // 接管可能留下多个没有投票权的旁观者。不能让后续路线或任何剧情段无人能提交。
    const auto eligible = [&](const VotePolicy& policy)
    {
        return policy.method == VoteMethod::Host || policy.unit == VoteUnit::Character ||
               policy.weights.empty() ||
               std::ranges::any_of(unique,
                                   [&](std::size_t owner)
                                   {
                                       return owner < policy.weights.size() &&
                                              policy.weights[owner] > 0;
                                   });
    };
    if (!eligible(setup.mode.route))
    {
        return false;
    }
    for (const auto& node : setup.nodes)
    {
        if (node.decision && !eligible(*node.decision))
        {
            return false;
        }
        for (const auto& branch : node.branches)
        {
            if (branch.decision && !eligible(*branch.decision))
            {
                return false;
            }
        }
    }
    return true;
}

bool validChoices(const std::vector<NodeOption>& options, const RunSetup& setup)
{
    std::set<std::uint32_t> ids;
    bool fallback = false;
    for (const auto& option : options)
    {
        if (!option.id || option.name.empty() || !ids.insert(option.id).second ||
            option.price < 0 || option.gold < 0 || option.heal < 0 ||
            (setup.economy.enabled && option.owner == ResourceOwner::Team) ||
            (option.owner != ResourceOwner::Personal && option.owner != ResourceOwner::Team) ||
            option.minCharacters == 0 || option.minParticipants == 0 ||
            (option.card &&
             std::ranges::find(setup.cards, *option.card, &battle::CardDefinition::id) ==
                 setup.cards.end()))
        {
            return false;
        }
        fallback |= option.minCharacters == 1 && option.minParticipants == 1;
    }
    return fallback;
}

bool validOptions(const Node& node, const RunSetup& setup)
{
    if (!decision::validFlow(node) ||
        (setup.economy.enabled && node.refresh.owner == ResourceOwner::Team))
    {
        return false;
    }
    if (node.kind != NodeKind::Shop && node.kind != NodeKind::Story)
    {
        return node.options.empty() && !node.decision && node.offerCount == 0;
    }
    if ((node.decision &&
         (node.kind != NodeKind::Story || !validVotes(*node.decision, setup.mode))) ||
        !validChoices(node.options, setup))
    {
        return false;
    }
    return std::ranges::all_of(node.branches,
                               [&](const StoryStep& branch)
                               {
                                   return (!branch.decision ||
                                           validVotes(*branch.decision, setup.mode)) &&
                                          validChoices(branch.options, setup);
                               });
}

std::size_t subject(const VotePolicy& policy, const RunSetup& setup, std::size_t seat)
{
    return policy.method == VoteMethod::Host || policy.unit == VoteUnit::Participant
               ? setup.controllers[seat]
               : seat;
}

std::uint32_t weight(const VotePolicy& policy, const RunSetup& setup, std::size_t seat)
{
    const auto id = subject(policy, setup, seat);
    if (policy.method == VoteMethod::Host)
    {
        return setup.controllers[seat] == std::ranges::min(setup.controllers) ? 1 : 0;
    }
    if (policy.weights.empty())
    {
        return 1;
    }
    // 续玩时原有资格者可能已经离开。仅剩一名实际操作者时，允许其继续。
    if (policy.unit == VoteUnit::Participant && std::ranges::all_of(setup.controllers,
                                                                    [id](std::size_t owner)
                                                                    {
                                                                        return owner == id;
                                                                    }))
    {
        return 1;
    }
    return policy.weights[id];
}

// 先按投票单位去重，主机平票策略只在主机选项同为最高票时适用。
template <typename Id>
std::optional<Id> tally(const VotePolicy& policy,
                        const RunSetup& setup,
                        const std::vector<RunState>& states,
                        std::optional<Id> RunState::* choice)
{
    using Ballots = std::map<Id, std::uint64_t>;
    Ballots totals;
    std::set<std::size_t> seen;
    std::optional<Id> host;
    const auto leader = std::ranges::min(setup.controllers);
    for (std::size_t i = 0; i < states.size(); ++i)
    {
        const auto votes = weight(policy, setup, i);
        if (!votes || !seen.insert(subject(policy, setup, i)).second)
        {
            continue;
        }
        const auto id = states[i].*choice;
        if (!id)
        {
            return std::nullopt;
        }
        totals[*id] += votes;
        if (!host && setup.controllers[i] == leader)
        {
            host = id;
        }
    }
    if (totals.empty() || (policy.method == VoteMethod::Unanimous && totals.size() > 1))
    {
        return std::nullopt;
    }
    const auto best = std::ranges::max_element(totals, {}, &Ballots::value_type::second);
    if (policy.tie == TieBreak::Host && host && totals.at(*host) == best->second)
    {
        return host;
    }
    return best->first;
}

const NodeOption* optionFor(const Node& node, std::uint32_t id)
{
    const auto it = std::ranges::find(node.options, id, &NodeOption::id);
    return it == node.options.end() ? nullptr : &*it;
}
} // namespace

bool decision::prepare(RunSetup& setup)
{
    const auto& mode = setup.mode;
    if (!mode.minParticipants || mode.minParticipants > mode.maxParticipants ||
        !mode.minCharacters || mode.minCharacters > mode.maxCharacters || mode.maxCharacters > 64 ||
        mode.maxParticipants > mode.maxCharacters || setup.seats < mode.minCharacters ||
        setup.seats > mode.maxCharacters || !mode.avatarCount ||
        (!mode.allowDuplicates && mode.maxCharacters > mode.avatarCount) || mode.startingGold < 0 ||
        mode.teamGold < 0 || !validVotes(mode.route, mode))
    {
        return false;
    }
    if (setup.controllers.empty())
    {
        setup.controllers.resize(setup.seats);
        std::iota(setup.controllers.begin(), setup.controllers.end(), std::size_t{0});
    }
    if (setup.avatars.empty())
    {
        for (std::size_t seat = 0; seat < setup.seats; ++seat)
        {
            setup.avatars.push_back(seat % mode.avatarCount);
        }
    }
    if (!validOwners(setup.controllers, setup, false) || setup.avatars.size() != setup.seats ||
        std::ranges::max(setup.avatars) >= mode.avatarCount)
    {
        return false;
    }
    // 准备阶段可省略预选，建局后始终保存逐战位的最终流派 ID。
    if (setup.economy.enabled && setup.styles.empty() && !setup.loadouts.empty())
    {
        std::vector<std::uint32_t> selected;
        for (std::size_t seat = 0; seat < setup.seats; ++seat)
        {
            const auto* kit = selectedLoadout(setup, seat);
            if (!kit)
            {
                return false;
            }
            selected.push_back(kit->id);
        }
        setup.styles = std::move(selected);
    }
    if (!validateStyles(setup))
    {
        return false;
    }
    const std::set<std::size_t> unique(setup.avatars.begin(), setup.avatars.end());
    return (mode.allowDuplicates || unique.size() == setup.seats) &&
           std::ranges::all_of(setup.nodes,
                               [&](const Node& node)
                               {
                                   return validOptions(node, setup);
                               });
}

bool Run::canVote(std::size_t seat) const
{
    if (seat >= seats())
    {
        return false;
    }
    const auto& player = state(seat);
    if (player.phase == RunPhase::Map)
    {
        return !hasOverflow() && weight(mSetup.mode.route, mSetup, seat) > 0;
    }
    if (player.phase != RunPhase::Shop && player.phase != RunPhase::Story)
    {
        return false;
    }
    const auto& policy = findNode(player.path.back())->decision;
    return !policy || weight(*policy, mSetup, seat) > 0;
}

bool Run::vote(std::size_t seat, NodeId id)
{
    const auto& team = state();
    if (team.phase != RunPhase::Map || !canVote(seat) ||
        std::ranges::find(team.choices, id) == team.choices.end())
    {
        return false;
    }
    const auto& policy = mSetup.mode.route;
    auto proposed = mStates;
    bool ready = true;
    for (std::size_t i = 0; i < seats(); ++i)
    {
        if (subject(policy, mSetup, i) == subject(policy, mSetup, seat))
        {
            proposed[i].routeVote = id;
        }
        ready &= !canVote(i) || proposed[i].routeVote.has_value();
    }
    if (!ready)
    {
        mStates = std::move(proposed);
        mConflict = false;
        return true;
    }
    if (const auto result = tally(policy, mSetup, proposed, &RunState::routeVote))
    {
        return commitRoute(*result);
    }
    for (auto& player : mStates)
    {
        player.routeVote.reset();
    }
    mConflict = true;
    return true;
}

bool Run::choose(std::size_t seat, std::uint32_t optionId)
{
    if ((state().phase != RunPhase::Shop && state().phase != RunPhase::Story) || !canVote(seat) ||
        state(seat).confirmed)
    {
        return false;
    }
    const auto& node = *findNode(state().path.back());
    if (optionId && !optionFor(node, optionId))
    {
        return false;
    }
    for (std::size_t i = 0; i < seats(); ++i)
    {
        if (i == seat || (node.decision && subject(*node.decision, mSetup, i) ==
                                               subject(*node.decision, mSetup, seat)))
        {
            mStates[i].option = optionId;
        }
    }
    mConflict = false;
    return true;
}

bool Run::confirm(std::size_t seat, bool yes)
{
    if ((state().phase != RunPhase::Shop && state().phase != RunPhase::Story) || !canVote(seat) ||
        !state(seat).option || state(seat).confirmed == yes)
    {
        return false;
    }
    const auto& node = *findNode(state().path.back());
    bool ready = true;
    for (std::size_t i = 0; i < seats(); ++i)
    {
        if (i == seat || (node.decision && subject(*node.decision, mSetup, i) ==
                                               subject(*node.decision, mSetup, seat)))
        {
            mStates[i].confirmed = yes;
        }
        ready &= !canVote(i) || mStates[i].confirmed;
    }
    if (ready && !resolveOptions(node))
    {
        for (auto& player : mStates)
        {
            player.confirmed = false;
        }
        mConflict = true;
    }
    return true;
}

bool Run::resolveOptions(const Node& node)
{
    const auto shared =
        node.decision ? tally(*node.decision, mSetup, mStates, &RunState::option) : std::nullopt;
    if (node.decision && !shared)
    {
        return false;
    }
    // 先检查同一份起始库存和余额。当次获得的金币不能用于支付另一人的请求。
    std::map<std::uint32_t, std::size_t> used;
    std::optional<std::uint32_t> next;
    std::int64_t teamCost = 0;
    std::int64_t teamGain = 0;
    constexpr int kLimit = std::numeric_limits<int>::max();
    for (std::size_t i = 0; i < seats(); ++i)
    {
        const auto& player = state(i);
        const auto* item = optionFor(node, shared ? *shared : *player.option);
        // 一支队伍只能进入同一个后续阶段。独立选项若通向不同分支则整组重选。
        const auto destination = item ? item->next : 0;
        if (next && *next != destination)
        {
            return false;
        }
        next = destination;
        if (!item)
        {
            continue;
        }
        const bool purchase = !shared || i == 0;
        if (purchase && item->stock && ++used[item->id] > item->stock)
        {
            return false;
        }
        if (economy().enabled)
        {
            continue;
        }
        if (item->owner == ResourceOwner::Team)
        {
            if (purchase)
            {
                teamCost += item->price;
                teamGain += item->gold;
            }
        }
        else if (player.gold < item->price || item->gold > kLimit - (player.gold - item->price))
        {
            return false;
        }
    }
    if (teamCost > mTeamGold || teamGain > kLimit - (mTeamGold - teamCost))
    {
        return false;
    }
    std::optional<Node> continuation;
    if (next.value_or(0) != 0)
    {
        continuation = decision::continuation(node, *next, mStates, mSetup);
        if (!continuation)
        {
            return false;
        }
    }
    if (economy().enabled && !settleEconomy(node, shared))
    {
        return false;
    }
    mTeamGold = static_cast<int>(mTeamGold - teamCost + teamGain);
    for (std::size_t i = 0; i < seats(); ++i)
    {
        auto& player = mStates[i];
        const auto* item = optionFor(node, shared ? *shared : *player.option);
        if (!item)
        {
            continue;
        }
        if (!economy().enabled && item->owner == ResourceOwner::Personal)
        {
            player.gold = player.gold - item->price + item->gold;
        }
        player.health += std::min(item->heal, player.maxHealth - player.health);
        if (item->card)
        {
            addCard(i, *item->card);
        }
    }
    if (continuation)
    {
        *std::ranges::find(mSetup.nodes, node.id, &Node::id) = std::move(*continuation);
        for (auto& player : mStates)
        {
            player.option.reset();
            player.confirmed = false;
        }
        mConflict = false;
    }
    else
    {
        returnToMap(node);
    }
    return true;
}

std::vector<std::int64_t> orderTotals(const Run& run)
{
    std::vector<std::int64_t> totals(run.wallets().size());
    const auto& current = run.state();
    if (!run.economy().enabled ||
        (current.phase != RunPhase::Shop && current.phase != RunPhase::Story))
    {
        return totals;
    }
    const auto& node = *run.findNode(current.path.back());
    if (!node.decision)
    {
        for (std::size_t i = 0; i < run.seats(); ++i)
        {
            if (const auto* item = optionFor(node, run.state(i).option.value_or(0)))
            {
                totals[run.playerId(i)] += item->price;
            }
        }
    }
    return totals;
}

bool Run::settleEconomy(const Node& node, std::optional<std::uint32_t> shared)
{
    // 独立选购按战位收费，剧情表决由投中该选项的最小稳定玩家编号赞助一次。
    // 共享选项的牌与治疗仍按角色发放，同一笔金币收益只对每个玩家发一次。
    auto costs = orderTotals(*this);
    std::vector<std::int64_t> gains(mWallets.size());
    std::set<std::pair<std::size_t, std::uint32_t>> paid;
    std::optional<std::size_t> sponsor;
    for (std::size_t seat = 0; seat < seats(); ++seat)
    {
        const auto player = playerId(seat);
        const auto choice = shared ? *shared : *state(seat).option;
        const auto* item = optionFor(node, choice);
        if (!item)
        {
            continue;
        }
        if (item->owner != ResourceOwner::Personal || item->price < 0 || item->gold < 0)
        {
            return false;
        }
        if (paid.emplace(player, choice).second)
        {
            gains[player] += item->gold;
        }
        if (shared && canVote(seat) && state(seat).option == shared && state(seat).confirmed &&
            (!sponsor || player < *sponsor))
        {
            sponsor = player;
        }
    }
    if (shared && *shared)
    {
        const auto* item = optionFor(node, *shared);
        if (!sponsor || !item)
        {
            return false;
        }
        costs[*sponsor] = item->price;
    }
    for (std::size_t i = 0; i < mWallets.size(); ++i)
    {
        if (costs[i] > mWallets[i] ||
            gains[i] > std::numeric_limits<int>::max() - (mWallets[i] - costs[i]))
        {
            return false;
        }
    }
    const auto reason = node.kind == NodeKind::Shop ? GoldReason::Purchase : GoldReason::Story;
    for (std::size_t i = 0; i < mWallets.size(); ++i)
    {
        if (costs[i])
        {
            changeGold(i, -static_cast<int>(costs[i]), reason);
        }
        if (gains[i])
        {
            changeGold(i, static_cast<int>(gains[i]), reason);
        }
    }
    return true;
}

bool Run::assign(std::vector<std::size_t> owners)
{
    if (!validOwners(owners, mSetup, true) ||
        mControlVersion == std::numeric_limits<std::uint64_t>::max())
    {
        return false;
    }
    if (owners == controllers())
    {
        return true;
    }
    mSetup.controllers = std::move(owners);
    ++mControlVersion;
    mConflict = false;
    // 移交时重新表决，独立购物草稿仍归角色，已生效的战斗操作不回退。
    const bool ballot =
        state().phase == RunPhase::Story && findNode(state().path.back())->decision.has_value();
    for (auto& player : mStates)
    {
        player.routeVote.reset();
        player.confirmed = false;
        if (ballot)
        {
            player.option.reset();
        }
    }
    return true;
}

bool Run::transfer(std::size_t actor,
                   ResourceOwner from,
                   ResourceOwner to,
                   std::size_t recipient,
                   int amount)
{
    if (state().phase != RunPhase::Map || actor >= seats() || recipient >= seats() || amount <= 0)
    {
        return false;
    }
    const auto& policy = mSetup.mode.transfers;
    const bool between = from == ResourceOwner::Personal && to == ResourceOwner::Personal &&
                         actor != recipient && policy.betweenCharacters;
    if (economy().enabled)
    {
        const auto source = playerId(actor);
        const auto target = playerId(recipient);
        if (!between || source == target || mWallets[source] < amount ||
            mWallets[target] > std::numeric_limits<int>::max() - amount)
        {
            return false;
        }
        changeGold(source, -amount, GoldReason::Transfer);
        changeGold(target, amount, GoldReason::Transfer);
        return true;
    }
    const bool deposit = from == ResourceOwner::Personal && to == ResourceOwner::Team &&
                         actor == recipient && policy.deposit;
    const bool withdraw = from == ResourceOwner::Team && to == ResourceOwner::Personal &&
                          actor == recipient && policy.withdraw;
    if (!between && !deposit && !withdraw)
    {
        return false;
    }
    auto& source = withdraw ? mTeamGold : mStates[actor].gold;
    auto& target = deposit ? mTeamGold : mStates[recipient].gold;
    if (source < amount || target > std::numeric_limits<int>::max() - amount)
    {
        return false;
    }
    source -= amount;
    target += amount;
    return true;
}

const std::vector<std::size_t>& Run::controllers() const
{
    return mSetup.controllers;
}

const std::vector<std::size_t>& Run::avatars() const
{
    return mSetup.avatars;
}

std::uint64_t Run::controlVersion() const
{
    return mControlVersion;
}

int Run::teamGold() const
{
    return mTeamGold;
}

bool Run::conflict() const
{
    return mConflict;
}
} // namespace milk::application

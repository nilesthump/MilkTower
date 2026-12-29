#include "Decision.hpp"
#include "Stage.hpp"

#include "milk/application/Economy.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/Random.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace milk::application
{
bool decision::validFlow(const Node& node)
{
    if (node.refreshCount || node.storyStep || !node.offerPool.empty() || node.offerCount > 3 ||
        node.branches.size() > 16)
    {
        return false;
    }
    const auto& refresh = node.refresh;
    if (refresh.limit)
    {
        if (node.kind != NodeKind::Shop || !node.offerCount || refresh.price <= 0 ||
            refresh.limit > 16 || node.options.size() <= node.offerCount ||
            (refresh.owner != ResourceOwner::Personal && refresh.owner != ResourceOwner::Team))
        {
            return false;
        }
    }
    else if (refresh.price)
    {
        return false;
    }
    if (node.kind != NodeKind::Story)
    {
        return node.branches.empty() && std::ranges::none_of(node.options,
                                                             [](const NodeOption& item)
                                                             {
                                                                 return item.next != 0;
                                                             });
    }

    // 零号是入口，后续只能引用更大的正编号。按编号顺序可一次排除环、悬空链接和孤立段。
    std::map<std::uint32_t, const std::vector<NodeOption>*> steps{{0, &node.options}};
    for (const auto& branch : node.branches)
    {
        if (branch.name.empty() || !steps.emplace(branch.id, &branch.options).second)
        {
            return false;
        }
    }
    std::set<std::uint32_t> reached{0};
    for (const auto& [id, options] : steps)
    {
        if (!reached.contains(id))
        {
            return false;
        }
        for (const auto& option : *options)
        {
            if (option.next == 0)
            {
                continue;
            }
            if (option.next <= id || !steps.contains(option.next))
            {
                return false;
            }
            reached.insert(option.next);
        }
    }
    return true;
}

std::optional<Node> decision::continuation(const Node& current,
                                           std::uint32_t next,
                                           const std::vector<RunState>& states,
                                           const RunSetup& setup)
{
    const auto it = std::ranges::find(current.branches, next, &StoryStep::id);
    if (current.kind != NodeKind::Story || it == current.branches.end() ||
        next <= current.storyStep)
    {
        return std::nullopt;
    }
    auto candidate = current;
    candidate.name = it->name;
    candidate.options = it->options;
    candidate.decision = it->decision;
    candidate.storyStep = next;
    candidate.offerCount = 0;
    candidate.revealed = false;
    if (!stage::reveal(candidate, states, setup.controllers, setup))
    {
        return std::nullopt;
    }
    return candidate;
}

bool Run::canRefresh(std::size_t actor) const
{
    if (actor >= seats() || state().phase != RunPhase::Shop ||
        std::ranges::any_of(mStates, &RunState::confirmed))
    {
        return false;
    }
    const auto& node = *findNode(state().path.back());
    const auto& policy = node.refresh;
    if (economy().enabled && policy.owner != ResourceOwner::Personal)
    {
        return false;
    }
    const auto funds = policy.owner == ResourceOwner::Team ? mTeamGold : balance(actor);
    return node.refreshCount < policy.limit && policy.price > 0 && funds >= policy.price &&
           !node.options.empty() && node.offerPool.size() > node.options.size();
}

bool Run::refresh(std::size_t actor)
{
    if (!canRefresh(actor))
    {
        return false;
    }
    auto& node = *std::ranges::find(mSetup.nodes, state().path.back(), &Node::id);
    const auto size = node.options.size();
    auto offers = node.offerPool;
    auto cursor = stage::refreshSeed(node);
    random::shuffle(offers, cursor);
    // 保证收费后至少出现一件当前未展示的商品，不反复取样。
    if (std::ranges::is_permutation(offers.begin(),
                                    offers.begin() + static_cast<std::ptrdiff_t>(size),
                                    node.options.begin(),
                                    node.options.end(),
                                    {},
                                    &NodeOption::id,
                                    &NodeOption::id))
    {
        std::swap(offers[size - 1], offers[size]);
    }
    offers.resize(size);
    if (economy().enabled)
    {
        changeGold(playerId(actor), -node.refresh.price, GoldReason::Refresh);
    }
    else
    {
        auto& funds = node.refresh.owner == ResourceOwner::Team ? mTeamGold : mStates[actor].gold;
        funds -= node.refresh.price;
    }
    ++node.refreshCount;
    node.encounterState = cursor;
    node.options = std::move(offers);
    for (auto& player : mStates)
    {
        player.option.reset();
    }
    mConflict = false;
    return true;
}
} // namespace milk::application

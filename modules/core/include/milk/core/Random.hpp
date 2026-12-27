#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace milk::random
{
/// SplitMix64 的状态由调用方持有，和牌区一起复制与回退。只用于玩法随机。
[[nodiscard]] constexpr std::uint64_t next(std::uint64_t& state)
{
    state += 0x9e3779b97f4a7c15ULL;
    auto value = state;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

/// 反向 Fisher-Yates，拒绝不够凑齐一个区间的余数段。避免平台标准库的采样差异。
template <typename T>
void shuffle(std::vector<T>& items, std::uint64_t& state)
{
    for (std::size_t count = items.size(); count > 1; --count)
    {
        const std::uint64_t threshold = (std::uint64_t{0} - count) % count;
        auto value = next(state);
        while (value < threshold)
        {
            value = next(state);
        }
        std::swap(items[count - 1], items[static_cast<std::size_t>(value % count)]);
    }
}
} // namespace milk::random

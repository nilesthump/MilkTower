#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace milk::application
{
/// 静态兼容图只允许五个已知槽位、预乘 RGBA8 和固定像素上限，无法携带路径或脚本。
struct Portraits
{
    static constexpr std::size_t kSide = 128;
    static constexpr std::size_t kBytes = kSide * kSide * 4;
    std::array<std::string, 5> pixels;
    [[nodiscard]] std::uint32_t missing() const;
    [[nodiscard]] std::string offer(std::uint32_t mask) const;
    [[nodiscard]] static std::optional<Portraits> read(std::string_view bytes);
    void fill(const Portraits& other);
};
} // namespace milk::application

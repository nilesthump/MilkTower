#pragma once

#include "milk/core/BattleTypes.hpp"
#include "milk/viewmodel/Game.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace milk::viewmodel::ui
{
using Color = std::uint32_t;

inline constexpr Color kInk = 0x16152e;
inline constexpr Color kBlue = 0x292747;
inline constexpr Color kBorder = 0x595781;
inline constexpr Color kMint = 0x82efc1;
inline constexpr Color kGold = 0xffd079;
inline constexpr Color kRose = 0xff8694;
inline constexpr Color kPaper = 0xfff2d0;
inline constexpr Color kWhite = 0xfff9ed;
inline constexpr Color kLilac = 0xccc3ee;
inline constexpr std::array<Color, kHeroes.size()> kDeckTints{0x66ebcf,
                                                              0xffc559,
                                                              0xd2a2ff,
                                                              0xff9470,
                                                              0x87cdff};
inline constexpr std::size_t kPageSize = 5;

void box(Screen& screen, Rect rect, Color tint, int opacity = 255);
void text(Screen& screen, Rect rect, std::string value, int size, Color tint = kWhite);
void sprite(Screen& screen, Rect rect, std::string name, int opacity = 255);
void panel(Screen& screen, Rect rect, Color fill, Color rim);
void button(Screen& screen,
            Rect rect,
            std::string title,
            Action action,
            Color tint = kBlue,
            std::uint32_t id = 0);
void pages(Screen& screen, std::size_t page, std::size_t count, int y);
[[nodiscard]] std::string hp(int value, int maximum);
[[nodiscard]] bool targeted(const battle::CardDefinition& definition);
void illustration(Screen& screen, Rect rect, const battle::CardDefinition& card);
[[nodiscard]] std::string
stepText(const battle::CardDefinition& card, std::size_t index, bool expanded);
} // namespace milk::viewmodel::ui

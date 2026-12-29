#include "CombatEffects.hpp"

#include "2d/DrawNode.h"
#include "math/Color.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string_view>

namespace milk::presentation
{
namespace
{
using ax::DrawNode;
using ax::Vec2;
using Color = std::uint32_t;

constexpr Color kLight = 0xfffee2;
constexpr float kPi = std::numbers::pi_v<float>;

struct Bolt
{
    std::string_view actor;
    Color edge;
    Color body;
    Color shine;
    std::array<std::string_view, 9> sprite;
};

// 每行从左至右读取，1 是轮廓，2 是主体，3 是高光，4 是发光的核心。
constexpr std::array kBolts{Bolt{"frog",
                                 0x125f8a,
                                 0x10c8d4,
                                 0x94ffed,
                                 {"....111..",
                                  "...13331.",
                                  "..1344331",
                                  ".13343321",
                                  "133333221",
                                  ".13222221",
                                  "..122221.",
                                  "...1111..",
                                  "........."}},
                            Bolt{"egg",
                                 0xa3441b,
                                 0xffa62b,
                                 0xffed67,
                                 {"....1....",
                                  "...131...",
                                  "...131...",
                                  "111343111",
                                  "133444331",
                                  ".1234321.",
                                  "..13331..",
                                  ".1321231.",
                                  ".11...11."}},
                            Bolt{"mouse",
                                 0x4f228f,
                                 0xda69ff,
                                 0xffccff,
                                 {".....111.",
                                  "....1341.",
                                  "...1341..",
                                  "..1344111",
                                  ".13344431",
                                  "11144331.",
                                  "..1431...",
                                  ".1331....",
                                  ".111....."}},
                            Bolt{"chicken",
                                 0xaf2f2a,
                                 0xff651d,
                                 0xffc341,
                                 {"......11.",
                                  "....11231",
                                  "..1123321",
                                  "...133231",
                                  ".12332431",
                                  "11234431.",
                                  ".144231..",
                                  "131111...",
                                  "1........"}},
                            Bolt{"dog",
                                 0x933714,
                                 0xff922a,
                                 0xffec7c,
                                 {"..11.11..",
                                  ".1331331.",
                                  ".1331331.",
                                  "1111.1111",
                                  "131.1.131",
                                  "111343111",
                                  "..14441..",
                                  ".1332331.",
                                  ".1111111."}},
                            Bolt{"cap",
                                 0x722248,
                                 0xf73964,
                                 0xff9a7c,
                                 {"...111...",
                                  ".1133311.",
                                  ".1344321.",
                                  "133443221",
                                  "132222241",
                                  "122242221",
                                  ".1122211.",
                                  "...131...",
                                  "....1...."}},
                            Bolt{"bat",
                                 0x40247b,
                                 0x945cfe,
                                 0xea93ff,
                                 {"..1111...",
                                  "....1321.",
                                  ".....1331",
                                  "......141",
                                  "......141",
                                  ".....1341",
                                  "....1341.",
                                  "..11321..",
                                  ".11111..."}},
                            Bolt{"beetle",
                                 0x20334b,
                                 0x71b269,
                                 0xd3ed7d,
                                 {"....111..",
                                  "...1331..",
                                  "..133211.",
                                  "..134431.",
                                  "..134331.",
                                  ".132221..",
                                  "13311....",
                                  "111......",
                                  "........."}},
                            Bolt{"moth",
                                 0x353388,
                                 0x65c6ff,
                                 0xffea77,
                                 {".....1111",
                                  "....1331.",
                                  "...1341..",
                                  "..134111.",
                                  "..11331..",
                                  "...131...",
                                  "..131....",
                                  ".131.....",
                                  ".11......"}},
                            Bolt{"lantern",
                                 0x7a284b,
                                 0xff7c47,
                                 0xffde63,
                                 {"...111...",
                                  "...131...",
                                  ".1133311.",
                                  "133343331",
                                  "132343231",
                                  "132343231",
                                  ".1133311.",
                                  "...121...",
                                  "...111..."}},
                            Bolt{"king",
                                 0x762053,
                                 0xed245d,
                                 0xffd65c,
                                 {"....1....",
                                  "...131...",
                                  "..13331..",
                                  ".1344231.",
                                  "132442231",
                                  ".1322231.",
                                  "..13231..",
                                  "...131...",
                                  "....1...."}}};

static_assert(std::ranges::all_of(kBolts,
                                  [](const Bolt& bolt)
                                  {
                                      return std::ranges::all_of(
                                          bolt.sprite,
                                          [](std::string_view row)
                                          {
                                              return row.size() == 9 &&
                                                     row.find_first_not_of(".1234") ==
                                                         std::string_view::npos;
                                          });
                                  }));

float snap(float v)
{
    return std::round(v / 3) * 3;
}

void block(DrawNode& ink, Vec2 p, float w, float h, Color rgb, float alpha)
{
    if (alpha <= 0 || w <= 0 || h <= 0)
    {
        return;
    }
    const Vec2 lo{snap(p.x - w / 2), snap(p.y - h / 2)};
    const Vec2 hi = lo + Vec2{std::max(3.0f, snap(w)), std::max(3.0f, snap(h))};
    ink.drawSolidRect(
        lo,
        hi,
        {(rgb >> 16) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha});
}

Vec2 radial(float angle)
{
    return {std::cos(angle), std::sin(angle)};
}

void glint(DrawNode& ink, Vec2 p, float size, Color color, float alpha)
{
    block(ink, p, size * 2, 3, color, alpha);
    block(ink, p, 3, size * 2.5f, color, alpha);
    block(ink, p, size * 0.65f, size * 0.65f, kLight, alpha);
}

void projectile(DrawNode& ink, const Bolt& bolt, Vec2 p, float direction)
{
    const std::array colors{bolt.edge, bolt.body, bolt.shine, kLight};
    const Vec2 anchor{snap(p.x), snap(p.y)};
    for (int y = 0; y < 9; ++y)
    {
        const auto row = bolt.sprite[y];
        for (int x = 0; x < 9; ++x)
        {
            if (row[x] != '.')
            {
                const Vec2 cell = anchor + Vec2{direction * (x - 4) * 6.0f, (4 - y) * 6.0f};
                block(ink, cell, 6, 6, colors[row[x] - '1'], 1);
            }
        }
    }
}

// 连续命中交替倾斜，斩痕从一端划到另一端，尾端随时间收细。
void slash(DrawNode& ink, Vec2 center, float progress, int strike)
{
    const float direction = strike % 2 == 0 ? 1.0f : -1.0f;
    const float end = std::min(1.0f, 0.35f + progress * 3);
    const float fade = 1 - progress;
    for (int n = 0; n <= 38; ++n)
    {
        const float t = n / 38.0f;
        if (t > end || t < progress * progress)
        {
            continue;
        }
        const Vec2 p = center + Vec2{direction * (t - 0.5f) * 156, (t * t + t - 0.87f) * 76};
        const float width = 4 + 18 * std::sin(kPi * t) * fade;
        block(ink, p, width + 5, width + 5, 0xff5c38, 0.75f * fade);
        block(ink, p, width, width, 0xffd657, fade);
        block(ink, p, width * 0.56f, width * 0.56f, kLight, fade);
    }
}

void ward(DrawNode& ink, Vec2 center, float progress)
{
    const float pulse = 1 - (1 - progress) * (1 - progress);
    const float radius = 38 + 47 * pulse;
    for (int i = 0; i < 72; ++i)
    {
        const auto dir = radial(i * kPi / 36);
        const auto p = center + dir * radius;
        block(ink, p, 10, 10, 0x3385ed, 1 - progress);
        block(ink, p + dir * 4, 7, 7, 0x96f9ff, 1 - progress);
        if (i % 12 == 0)
        {
            glint(ink, p + dir * 9, 13, 0xd9ffff, 1 - progress);
        }
    }
}
} // namespace

void drawTrail(DrawNode& ink,
               std::string_view actor,
               Vec2 from,
               Vec2 to,
               float progress,
               int strike)
{
    if (progress < 0 || progress >= 2)
    {
        return;
    }
    const auto it = std::ranges::find(kBolts, actor, &Bolt::actor);
    const auto& bolt = it != kBolts.end() ? *it : kBolts.front();
    const float direction = from.x < to.x ? 1.0f : -1.0f;
    const float height = actor == "cap" ? 100.0f : (strike % 2 == 0 ? 44.0f : -23.0f);
    const auto path = [&](float t)
    {
        return from + (to - from) * t + Vec2{0, 4 * height * t * (1 - t)};
    };
    const float head = std::min(1.0f, progress);
    const float fadeStart = std::max(0.0f, progress - 1);
    const float tail = std::max(0.0f, head - 0.48f * (1 - fadeStart));
    const float fade = std::min(1.0f, 2 - progress);
    for (int i = 0; i <= 36; ++i)
    {
        const float u = i / 36.0f;
        const auto p = path(tail + (head - tail) * u);
        const float size = 6 + u * u * 17 * fade;
        block(ink, p, 12, size + 6, bolt.edge, 0.7f * u * fade);
        block(ink, p, 12, size, bolt.body, u * fade);
        block(ink, p, 12, size * 0.43f, bolt.shine, u * fade);
        if (i % 7 == 1)
        {
            const auto spark = p + Vec2{0, (i % 2 ? 1.0f : -1.0f) * (14 + 16 * (1 - u))};
            glint(ink, spark, 5 + 4 * u, bolt.shine, fade);
        }
    }
    if (progress < 1)
    {
        projectile(ink, bolt, path(head), direction);
    }
}

void drawImpact(DrawNode& ink, Vec2 center, float progress, bool guarded, int strike)
{
    if (progress < 0 || progress >= 1)
    {
        return;
    }
    if (guarded)
    {
        ward(ink, center, progress);
    }
    else
    {
        slash(ink, center, progress, strike);
    }
    const float fade = 1 - progress;
    const Color rim = guarded ? 0x4fb8ff : 0xff7938;
    const Color core = guarded ? 0xbfffff : 0xffed87;
    glint(ink, center, 54 * fade * fade, core, fade);
    for (int i = 0; i < 10; ++i)
    {
        const auto ray = radial(i * kPi / 5 + strike * 0.64f + 0.13f);
        const float range = (i % 3 == 0 ? 107 : 73) + (i % 4) * 6;
        const auto tip =
            center + ray * (range * (1 - fade * fade) + 9) - Vec2{0, 32 * progress * progress};
        for (int j = 4; j >= 0; --j)
        {
            const float size = (11 - j * 2) * fade;
            block(ink, tip - ray * (j * 7 * fade), size, size, j > 1 ? rim : core, fade);
        }
    }
}

void drawCast(DrawNode& ink, Vec2 center, float progress, bool healing)
{
    if (progress < 0 || progress >= 1)
    {
        return;
    }
    const Color color = healing ? 0x54ffb2 : 0x69ceff;
    if (!healing)
    {
        ward(ink, center, progress);
    }
    for (int i = 0; i < 8; ++i)
    {
        const float t = std::clamp(progress * 1.4f - i * 0.055f, 0.0f, 1.0f);
        const float wave = std::sin(t * kPi);
        const float side = (i % 2 ? -1.0f : 1.0f) * (48 + (i % 3) * 19);
        const auto p = center + Vec2{side * (1 - 0.24f * wave), 173 * t - 82};
        if (!healing)
        {
            glint(ink, p, 13 * wave, color, wave);
            continue;
        }
        block(ink, p, 21, 9, color, wave);
        block(ink, p, 9, 21, color, wave);
        block(ink, p, 15, 3, kLight, wave);
        block(ink, p, 3, 15, kLight, wave);
    }
}

void drawFall(DrawNode& ink, Vec2 foot, float progress, bool hero)
{
    if (progress < 0 || progress >= 1)
    {
        return;
    }
    const Color bright = hero ? 0xffdd65 : 0xf8b3f5;
    const Color dark = hero ? 0xda6344 : 0x885aed;
    const float fade = 1 - progress;
    // 尘埃沿地面向两侧扩散，碎片依次抛起、下落，星光继续上升。
    for (int i = 0; i < 18; ++i)
    {
        const float side = i % 2 ? 1.0f : -1.0f;
        const float speed = 46 + (i * 37) % 131;
        const float dx = side * speed * progress;
        const float height = 48 + (i * 43) % 110;
        const float dy = (i % 3 == 0) ? height * progress + 35 : 4 * height * progress * fade;
        const auto p = foot + Vec2{dx, dy};
        const float size = fade * (10 + i % 4 * 4);
        if (i % 3 == 0)
        {
            glint(ink, p, size, bright, fade);
        }
        else
        {
            block(ink, p, size, size, dark, fade);
            block(ink, p + Vec2{0, 3}, size * 0.8f, size * 0.8f, bright, fade);
        }
        const auto dust = foot + Vec2{side * (21 + speed * (1 - fade * fade)), (i % 4) * 5.0f};
        block(ink, dust, size * 2, size, 0xfbe0bc, 0.74f * fade);
    }
}
} // namespace milk::presentation

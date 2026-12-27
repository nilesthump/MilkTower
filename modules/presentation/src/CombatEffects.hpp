#pragma once

#include "math/Vec2.h"

#include <string_view>

namespace ax
{
class DrawNode;
}

namespace milk::presentation
{
/// 在主线程将当前帧的特效追加到共享画布，坐标以左下角为原点。调用方负责逐帧清空。
/// 飞行进度从 0 到 1，在 1 时命中，残迹在 2 时消失。其余效果均从 0 到 1。
void drawTrail(ax::DrawNode& ink,
               std::string_view actor,
               ax::Vec2 from,
               ax::Vec2 to,
               float progress,
               int strike);
void drawImpact(ax::DrawNode& ink, ax::Vec2 center, float progress, bool guarded, int strike);
void drawCast(ax::DrawNode& ink, ax::Vec2 center, float progress, bool healing);
void drawFall(ax::DrawNode& ink, ax::Vec2 foot, float progress, bool hero);
} // namespace milk::presentation

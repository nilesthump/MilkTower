#pragma once

#include "axmol.h"

#include <array>
#include <string>

namespace milk::presentation
{
// 同一姿势可同时包含出招、反伤和死亡。各包络均由已提交的节拍取样。
struct Gesture
{
    float windup = 0;
    float reach = 0;
    float arc = 0;
    float cast = 0;
    float recoil = 0;
    float flash = 0;
    float fall = 0;
    bool guarded = false;
};

enum class Joint
{
    Arm,
    Head,
    Tail,
    Left,
    Right,
    Count
};

/// 舞台在重画之前释放借用。各关节只引用原纹理，变换围绕各自的转轴计算。
class Puppet
{
public:
    void bind(ax::Sprite& sprite, std::string name, int hover);
    void pose(float clock, const Gesture& motion);
    [[nodiscard]] ax::Vec2 offset() const;
    [[nodiscard]] ax::Vec2 center() const;
    [[nodiscard]] ax::Vec2 foot() const;
    [[nodiscard]] const std::string& name() const;

private:
    void turn(Joint part, float degrees, float x = 0, float y = 0);
    void articulate(float clock, float breath, const Gesture& motion);
    void blink(float clock, const Gesture& motion);

    std::string mName;
    ax::Sprite* mBody = nullptr;
    ax::Node* mLids = nullptr;
    std::array<ax::Sprite*, static_cast<int>(Joint::Count)> mParts{};
    ax::Vec2 mBase;
    float mHover = 0;
    float mScale = 1;
    float mMotionScale = 1;
};
} // namespace milk::presentation

#include "Puppet.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <vector>

namespace milk::presentation
{
namespace
{
using ax::Vec2;

// 在朝向战场的原图上以 300 × 300 标注轮廓，原始长宽比由纹理决定。
// 两个相邻截面之间是一片梯形。躯干和关节使用完全相同的边线。
struct Cut
{
    float y;
    float left;
    float right;
};

struct Limb
{
    Joint joint;
    Vec2 hinge;
    std::vector<Cut> contour;
};

std::vector<Limb> pattern(std::string_view name)
{
    if (name == "frog")
    {
        return {
            {Joint::Arm,
             {109, 104},
             {{92, 95, 125},
              {103, 85, 136},
              {114, 86, 136},
              {127, 92, 177},
              {130, 95, 201},
              {144, 110, 221},
              {158, 166, 220},
              {164, 193, 209}}},
            {Joint::Left, {119, 211}, {{211, 0, 151}, {274, 0, 151}, {277, 0, 163}, {300, 0, 163}}},
            {Joint::Right,
             {182, 210},
             {{211, 151, 300}, {274, 151, 300}, {277, 163, 300}, {300, 163, 300}}}};
    }
    if (name == "chicken")
    {
        return {
            {Joint::Tail,
             {94, 159},
             {{42, 0, 137},
              {126, 0, 137},
              {147, 0, 104},
              {174, 0, 87},
              {198, 0, 83},
              {218, 0, 88}}},
            {Joint::Arm,
             {147, 170},
             {{148, 130, 154}, {166, 103, 170}, {193, 90, 172}, {217, 91, 149}, {234, 108, 125}}},
            {Joint::Head,
             {196, 53},
             {{0, 137, 300}, {46, 137, 300}, {53, 137, 300}, {65, 137, 166}}}};
    }
    if (name == "dog")
    {
        return {
            {Joint::Tail, {59, 142}, {{70, 0, 88}, {116, 0, 86}, {137, 0, 71}, {157, 0, 42}}},
            {Joint::Left, {160, 32}, {{0, 84, 184}, {27, 84, 173}, {49, 84, 143}, {85, 95, 128}}},
            {Joint::Right,
             {221, 33},
             {{0, 195, 300}, {27, 205, 300}, {52, 235, 300}, {85, 251, 300}}},
            {Joint::Arm,
             {148, 208},
             {{193, 124, 164},
              {231, 130, 171},
              {251, 136, 174},
              {263, 134, 196},
              {300, 131, 198}}}};
    }
    if (name == "mouse")
    {
        return {
            {Joint::Arm,
             {245, 146},
             {{81, 249, 300}, {88, 234, 300}, {104, 231, 300}, {124, 227, 300}, {165, 252, 300}}},
            {Joint::Tail, {110, 266}, {{196, 0, 78}, {235, 0, 100}, {263, 0, 113}, {283, 0, 112}}},
            {Joint::Left, {133, 78}, {{0, 0, 162}, {53, 0, 150}, {77, 0, 124}, {109, 0, 117}}},
            {Joint::Right,
             {191, 59},
             {{0, 169, 300},
              {49, 175, 300},
              {72, 209, 300},
              {81, 218, 246},
              {88, 219, 232},
              {93, 223, 228}}}};
    }
    if (name == "moth")
    {
        return {{Joint::Left, {109, 148}, {{37, 0, 103}, {180, 0, 103}, {270, 0, 108}}},
                {Joint::Right, {191, 148}, {{37, 197, 300}, {180, 197, 300}, {270, 192, 300}}}};
    }
    if (name == "bat")
    {
        return {
            {Joint::Left,
             {76, 140},
             {{27, 0, 86}, {100, 0, 87}, {132, 0, 78}, {176, 0, 72}, {203, 0, 71}}},
            {Joint::Right,
             {219, 140},
             {{27, 215, 300}, {100, 214, 300}, {132, 216, 300}, {176, 224, 300}, {203, 224, 300}}}};
    }
    if (name == "cap")
    {
        return {
            {Joint::Left, {70, 245}, {{224, 0, 62}, {243, 0, 82}, {263, 0, 107}, {300, 0, 109}}},
            {Joint::Right,
             {192, 245},
             {{224, 213, 300}, {243, 194, 300}, {263, 168, 300}, {300, 168, 300}}}};
    }
    if (name == "king")
    {
        return {{Joint::Head,
                 {156, 104},
                 {{0, 72, 241}, {95, 83, 230}, {106, 96, 218}, {113, 100, 207}, {120, 129, 183}}}};
    }
    return {};
}

struct Mesh
{
    std::vector<ax::V3F_C4B_T2F> vertices;
    std::vector<unsigned short> indices;

    void add(const ax::Sprite& sprite, Cut a, Cut b, Vec2 ink = {-1, -1})
    {
        if (a.left >= a.right && b.left >= b.right)
        {
            return;
        }
        const auto& uv = sprite.getQuad();
        const auto size = sprite.getContentSize();
        const auto corner = [&](float x, float y)
        {
            const auto u = (ink.x < 0 ? x : ink.x) / 300;
            const auto v = (ink.y < 0 ? y : ink.y) / 300;
            vertices.push_back({{x * size.width / 300, (300 - y) * size.height / 300, 0},
                                ax::Color4B::WHITE,
                                {std::lerp(uv.tl.texCoords.x, uv.tr.texCoords.x, u),
                                 std::lerp(uv.tl.texCoords.y, uv.bl.texCoords.y, v)}});
        };
        const auto start = vertices.size();
        corner(a.left, a.y);
        corner(b.left, b.y);
        corner(a.right, a.y);
        corner(b.right, b.y);
        for (int i : {0, 1, 2, 2, 1, 3})
        {
            indices.push_back(static_cast<unsigned short>(start + i));
        }
    }

    void install(ax::Sprite& part)
    {
        ax::PolygonInfo info;
        info.setTriangles({vertices.data(),
                           indices.data(),
                           static_cast<unsigned>(vertices.size()),
                           static_cast<unsigned>(indices.size())});
        // Axmol 在 setPolygonInfo 中复制数据，构造用的临时顶点随后即可释放。
        part.setPolygonInfo(info);
    }
};

Cut at(const Limb& limb, float y)
{
    const auto& rows = limb.contour;
    for (std::size_t n = 1; n < rows.size(); ++n)
    {
        if (y <= rows[n].y)
        {
            const auto& a = rows[n - 1];
            const auto& b = rows[n];
            const float t = (y - a.y) / (b.y - a.y);
            return {y, std::lerp(a.left, b.left, t), std::lerp(a.right, b.right, t)};
        }
    }
    return rows.back();
}

// 肩、髋、冠冕下方被原画遮住的色块，从同一角色采样。只在关节离开原位时可见。
void lining(Mesh& body, const ax::Sprite& sprite, std::string_view name)
{
    auto patch = [&](Vec2 sample, std::initializer_list<Cut> rows)
    {
        for (auto p = rows.begin() + 1; p != rows.end(); ++p)
        {
            body.add(sprite, *(p - 1), *p, sample);
        }
    };
    if (name == "frog")
    {
        patch({103, 89}, {{88, 84, 134}, {141, 78, 181}, {167, 116, 199}});
        patch({170, 112}, {{113, 141, 220}, {139, 127, 225}, {164, 159, 218}});
        patch({155, 191}, {{208, 91, 209}, {224, 96, 139}});
        patch({155, 191}, {{208, 153, 204}, {224, 162, 193}});
    }
    else if (name == "chicken")
    {
        patch({147, 149}, {{137, 119, 161}, {181, 86, 172}, {210, 92, 182}, {238, 109, 142}});
        patch({174, 77}, {{47, 176, 214}, {65, 162, 221}});
    }
    else if (name == "dog")
    {
        patch({145, 207}, {{189, 114, 175}, {231, 122, 178}, {247, 136, 168}});
        patch({190, 46}, {{27, 152, 228}, {66, 139, 239}});
    }
    else if (name == "mouse")
    {
        patch({197, 114}, {{122, 215, 230}, {160, 218, 251}, {173, 232, 247}});
        patch({147, 97}, {{54, 131, 185}, {93, 117, 208}});
    }
    else if (name == "cap")
    {
        patch({139, 234}, {{223, 70, 108}, {247, 77, 113}});
        patch({139, 234}, {{224, 167, 207}, {247, 162, 185}});
    }
    else if (name == "king")
    {
        patch({124, 120}, {{96, 114, 194}, {104, 99, 210}, {125, 87, 221}});
    }
    else if (name == "bat")
    {
        patch({152, 156}, {{112, 80, 214}, {146, 68, 229}, {182, 76, 221}});
    }
}

Mesh torso(const ax::Sprite& sprite, const std::vector<Limb>& limbs, std::string_view name)
{
    Mesh body;
    lining(body, sprite, name);
    std::vector<float> levels{0, 210, 300};
    for (const auto& limb : limbs)
    {
        for (const auto& p : limb.contour)
        {
            levels.push_back(p.y);
        }
    }
    std::ranges::sort(levels);
    for (std::size_t n = 1; n < levels.size(); ++n)
    {
        const auto top = levels[n - 1], bottom = levels[n];
        if (top == bottom)
        {
            continue;
        }
        std::vector<const Limb*> slices;
        for (const auto& limb : limbs)
        {
            if (top >= limb.contour.front().y && bottom <= limb.contour.back().y)
            {
                slices.push_back(&limb);
            }
        }
        std::ranges::sort(slices,
                          {},
                          [&](const Limb* p)
                          {
                              return at(*p, top).left;
                          });
        // 图集的相邻精灵边缘在原取样矩形的空白角内。
        float a = name == "king" && top < 210 ? 13 : 0;
        float b = a;
        for (auto* p : slices)
        {
            const auto start = at(*p, top), end = at(*p, bottom);
            body.add(sprite, {top, a, start.left}, {bottom, b, end.left});
            a = start.right;
            b = end.right;
        }
        const float right = name == "bat" && top >= 210 ? 270 : 300;
        body.add(sprite, {top, a, right}, {bottom, b, right});
    }
    return body;
}

ax::Sprite* piece(ax::Sprite& body, Mesh& mesh, Vec2 pivot)
{
    auto* node = ax::Sprite::createWithTexture(body.getTexture(), body.getTextureRect());
    mesh.install(*node);
    node->setAnchorPoint({pivot.x / 300, 1 - pivot.y / 300});
    node->setPosition(node->getAnchorPointInPoints());
    body.addChild(node);
    return node;
}

ax::Node* eyelids(ax::Sprite& body, std::string_view name)
{
    Mesh eyes;
    auto lid = [&](float x, float y, float r, Vec2 skin, Vec2 pupil)
    {
        eyes.add(body, {y - r, x - r, x + r}, {y + r, x - r, x + r}, skin);
        eyes.add(body, {y, x - r * .65f, x + r * .65f}, {y + 4, x - r * .65f, x + r * .65f}, pupil);
    };
    if (name == "frog")
    {
        lid(180, 27, 12, {159, 28}, {180, 27});
    }
    if (name == "egg")
    {
        for (float x : {111, 187})
        {
            lid(x, 71, 18, {x, 92}, {x, 71});
        }
    }
    if (name == "mouse")
    {
        for (float x : {154, 204})
        {
            lid(x, 87, 13, {x, 105}, {x, 87});
        }
    }
    if (name == "chicken")
    {
        lid(194, 75, 13, {179, 86}, {194, 75});
        lid(237, 75, 7, {227, 76}, {237, 75});
    }
    if (eyes.vertices.empty())
    {
        return nullptr;
    }
    auto* node = piece(body, eyes, {150, 150});
    node->setVisible(false);
    return node;
}
} // namespace

void Puppet::bind(ax::Sprite& sprite, std::string name, int hover)
{
    mBody = &sprite;
    mName = std::move(name);
    mScale = sprite.getScale();
    const auto dimensions = sprite.getContentSize();
    const float pixels = std::max(dimensions.width, dimensions.height) * mScale;
    mMotionScale = pixels < 140 ? pixels / 192.f : 1.f;
    mBase = sprite.getPosition();
    mHover = static_cast<float>(hover);
    sprite.setCascadeColorEnabled(true);
    sprite.setCascadeOpacityEnabled(true);
    auto limbs = pattern(mName);
    for (const auto& part : limbs)
    {
        Mesh mesh;
        for (std::size_t i = 1; i < part.contour.size(); ++i)
        {
            mesh.add(sprite, part.contour[i - 1], part.contour[i]);
        }
        mParts[static_cast<int>(part.joint)] = piece(sprite, mesh, part.hinge);
    }
    mLids = eyelids(sprite, mName);
    if (!limbs.empty())
    {
        torso(sprite, limbs, mName).install(sprite);
    }
}

void Puppet::turn(Joint part, float degrees, float x, float y)
{
    if (auto* sprite = mParts[static_cast<int>(part)])
    {
        sprite->setRotation(degrees);
        const auto size = sprite->getContentSize();
        sprite->setPosition(sprite->getAnchorPointInPoints() +
                            Vec2(x * size.width / 300, y * size.height / 300));
    }
}

ax::Vec2 Puppet::offset() const
{
    return mBody->getPosition() - mBase;
}

ax::Vec2 Puppet::center() const
{
    return mBase + Vec2(0, mScale * mBody->getContentSize().height * 0.51f);
}

ax::Vec2 Puppet::foot() const
{
    return mBase - Vec2(0, mHover);
}

const std::string& Puppet::name() const
{
    return mName;
}

void Puppet::blink(float clock, const Gesture& motion)
{
    if (mLids)
    {
        mLids->setVisible(std::fmod(clock + 0.75f, 3.25f) < 0.14f || motion.recoil > 0.6f ||
                          motion.fall > 0.12f);
    }
}

void Puppet::articulate(float clock, float breath, const Gesture& p)
{
    const float drive = p.reach - p.windup * .5f;
    const float lift = std::max(p.arc, p.cast);
    const float stagger = p.recoil + p.fall;
    const float flutter = std::sin(clock * 11);
    if (mName == "frog")
    {
        turn(Joint::Arm,
             6 * breath - 32 * drive - 20 * p.cast + 14 * stagger,
             29 * drive,
             3 * breath);
        turn(Joint::Left, 21 * lift - 6 * p.recoil, -6 * lift, 7 * lift);
        turn(Joint::Right, -24 * lift, 10 * lift, 5 * lift);
    }
    else if (mName == "mouse")
    {
        turn(Joint::Left, 6 * breath - 20 * stagger, -2 * stagger);
        turn(Joint::Right, -6 * breath + 16 * stagger, 2 * stagger);
        turn(Joint::Arm, 10 * breath + 47 * drive - 16 * p.cast + 28 * p.fall, 9 * drive, 8 * lift);
        turn(Joint::Tail, 13 * std::sin(5 * clock) - 24 * drive - 15 * lift);
    }
    else if (mName == "chicken")
    {
        turn(Joint::Arm, 9 * breath + 48 * drive + 12 * flutter * lift, 2 * drive, 10 * drive);
        turn(Joint::Tail, 5 * breath + 16 * drive - 6 * stagger);
        turn(Joint::Head, 7 * breath - 18 * drive + 10 * stagger);
    }
    else if (mName == "dog")
    {
        turn(Joint::Tail, 26 * flutter - 14 * drive);
        turn(Joint::Arm, 4 * breath - 50 * drive - 17 * p.cast, 8 * drive, 6 * lift);
        turn(Joint::Left, 6 * breath + 26 * lift + 11 * stagger);
        turn(Joint::Right, -6 * breath - 26 * lift - 11 * stagger);
    }
    else if (mName == "cap")
    {

        turn(Joint::Left, 30 * lift, -4 * lift, 7 * lift);
        turn(Joint::Right, -34 * lift, 4 * lift, 7 * lift);
    }
    else if (mName == "bat" || mName == "moth")
    {
        const float flap = 34 * std::sin(14 * clock) + 11 * drive - 23 * p.fall;
        turn(Joint::Left, flap);
        turn(Joint::Right, -flap);
    }
    else if (mName == "king")
    {
        turn(Joint::Head,
             4 * breath + 12 * p.recoil + 48 * p.fall,
             13 * p.fall,
             4 + 5 * breath + 20 * lift + 31 * stagger);
    }
}

void Puppet::pose(float clock, const Gesture& p)
{
    const bool airborne = mHover > 0;
    const bool heavy = mName == "king";
    const bool egg = mName == "egg";
    const bool hero =
        !(airborne || heavy || mName == "cap" || mName == "beetle" || mName == "lantern");
    const float direction = hero ? 1 : -1;
    const float breath = std::sin(clock * (heavy ? 3.2f : 4.05f));
    const float drop = std::clamp(p.fall * 1.65f, 0.f, 1.f);
    const float tumble = drop * drop * (3 - 2 * drop);
    const float push = p.reach - 0.26f * p.windup;
    const float distance = heavy ? 70.f : (airborne ? 187.f : 129.f);
    const float jump = heavy ? 26.f : (egg ? 83.f : (airborne ? -38.f : 47.f));
    const float hop = airborne ? 13 * std::sin(5 * clock) : 0;
    const float spin = egg ? 39.f : (heavy ? 6.f : 13.f);
    float angle = (airborne ? breath * 1.3f : 0.f) + spin * push - 12 * p.recoil - 8 * p.cast;
    angle -= (airborne ? 142 : 72) * tumble;
    const float dx = distance * push - 39 * p.recoil + 30 * tumble;
    float dy = hop + jump * p.arc + 18 * p.cast + 8 * p.recoil;
    // 按重心补偿侧倒时的脚底支点，空中单位额外落向地面。
    dy += tumble * (airborne ? -mHover / mMotionScale : 4) + 42 * drop * (1 - drop);
    if (airborne)
    {
        angle += -21 * p.arc;
    }
    if (mName == "cap")
    {
        dy += 23 * p.arc;
        angle += 10 * push;
    }
    if (mName == "beetle")
    {
        angle += 20 * p.windup - 30 * p.reach;
        dy -= 30 * p.arc;
    }
    if (mName == "lantern")
    {
        angle -= 6 * p.cast;
        dy += 16 * p.cast;
    }
    if (mName == "dog")
    {
        angle -= 7 * p.reach;
        dy += 12 * p.arc;
    }
    const float squash =
        (heavy ? .065f : .032f) * breath - .16f * p.windup - .08f * p.recoil + .04f * p.arc;
    mBody->setScale(mScale * (1 - .5f * squash - .59f * tumble),
                    mScale * (1 + squash - .42f * tumble));
    mBody->setPosition(
        mBase + Vec2(std::round(direction * dx * mMotionScale), std::round(dy * mMotionScale)));
    mBody->setRotation(direction * angle);
    const auto fade = std::clamp((p.fall - .42f) / .53f, 0.f, 1.f);
    mBody->setOpacity(static_cast<std::uint8_t>(255 * (1 - fade)));
    const float glow = std::clamp(p.flash, 0.f, 1.f);
    const auto dim = static_cast<std::uint8_t>(255 - 182 * glow);
    mBody->setColor(p.guarded ? ax::Color3B(dim, 242, 255) : ax::Color3B(255, dim, dim));
    articulate(clock, breath, p);
    blink(clock, p);
}
} // namespace milk::presentation

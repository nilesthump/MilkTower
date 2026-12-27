#include "milk/presentation/Scene.hpp"

#include "CombatMotion.hpp"
#include "milk/viewmodel/Game.hpp"

#include "axmol.h"
#include "base/Utils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace milk::presentation
{
namespace
{
using viewmodel::Game;
using viewmodel::Item;
using viewmodel::Kind;

ax::Color3B color(std::uint32_t rgb)
{
    return {static_cast<std::uint8_t>(rgb >> 16),
            static_cast<std::uint8_t>(rgb >> 8),
            static_cast<std::uint8_t>(rgb)};
}

ax::Label* label(ax::Node& scene, const Item& item, int height = 720)
{
    const auto& r = item.rect;
    auto* node = ax::Label::createWithTTF(item.value,
                                          "fonts/Tower.otf",
                                          item.size,
                                          ax::Vec2(r.w, r.h),
                                          ax::TextHAlignment::CENTER,
                                          ax::TextVAlignment::CENTER);
    if (!node)
    {
        return nullptr;
    }
    node->setOverflow(ax::Label::Overflow::SHRINK);
    node->setColor(color(item.rgb));
    node->setPosition(r.x + r.w * 0.5f, height - r.y - r.h * 0.5f);
    scene.addChild(node);
    return node;
}

// 图集以原始像素记录，每个精灵保留透明边缘。角色与物品按独立矩形取样。
struct Region
{
    std::string_view name;
    viewmodel::Rect bounds;
};

constexpr std::array kRegions{Region{"cap", {382, 56, 316, 294}},
                              Region{"bat", {706, 81, 376, 250}},
                              Region{"king", {1062, 8, 384, 352}},
                              Region{"heart", {63, 432, 254, 227}},
                              Region{"sword", {379, 382, 309, 309}},
                              Region{"needles", {737, 391, 290, 280}},
                              Region{"wave", {1075, 388, 332, 296}},
                              Region{"star", {25, 728, 337, 289}},
                              Region{"shield", {395, 721, 276, 312}},
                              Region{"leaf", {747, 764, 280, 270}},
                              Region{"fire", {1094, 717, 303, 315}}};

ax::Sprite* image(const Item& item)
{
    const auto& heroes = viewmodel::kHeroes;
    if (std::ranges::find(heroes, item.value, &viewmodel::Hero::sprite) != heroes.end())
    {
        const auto path = "art/heroes/" + item.value + ".png";
        if (!ax::FileUtils::getInstance()->isFileExist(path))
        {
            return nullptr;
        }
        auto* node = ax::Sprite::create(path);
        if (node && (item.value == "frog" || item.value == "mouse"))
        {
            // 左侧站位朝向右侧敌人，保留原始贴图。
            node->setFlippedX(true);
        }
        return node;
    }
    const bool landscape = item.value == "tower" || item.value == "arena";
    const char* path = landscape ? "art/Valley.png" : "art/Atlas.png";
    if (item.value == "arena" && ax::FileUtils::getInstance()->isFileExist("art/Terrace.png"))
    {
        path = "art/Terrace.png";
    }
    if (!ax::FileUtils::getInstance()->isFileExist(path))
    {
        return nullptr;
    }
    if (landscape)
    {
        return ax::Sprite::create(path);
    }
    for (const auto& region : kRegions)
    {
        if (region.name == item.value)
        {
            const auto& r = region.bounds;
            return ax::Sprite::create(path, ax::Rect(r.x, r.y, r.w, r.h));
        }
    }
    return nullptr;
}

ax::Node* draw(ax::Node& scene, const Item& item, int height = 720)
{
    const auto& r = item.rect;
    if (r.w <= 0 || r.h <= 0)
    {
        return nullptr;
    }
    if (item.kind == Kind::Text)
    {
        return label(scene, item, height);
    }
    if (item.kind == Kind::Box)
    {
        const auto rgb = color(item.rgb);
        auto* node =
            ax::LayerColor::create({rgb.r, rgb.g, rgb.b, static_cast<std::uint8_t>(item.opacity)},
                                   r.w,
                                   r.h);
        node->setPosition(r.x, height - r.y - r.h);
        scene.addChild(node);
        return node;
    }
    if (auto* node = image(item))
    {
        const auto size = node->getContentSize();
        node->getTexture()->setAliasTexParameters();
        node->setScale(std::min(r.w / size.width, r.h / size.height));
        node->setPosition(r.x + r.w * 0.5f, height - r.y - r.h * 0.5f);
        node->setOpacity(static_cast<std::uint8_t>(item.opacity));
        scene.addChild(node);
        return node;
    }
    if (item.value == "arena" || item.value == "tower")
    {
        return nullptr;
    }
    // 缺图时保留可见战位与图标提示，文字、点击区域及规则不依赖素材。
    const auto& heroes = viewmodel::kHeroes;
    const auto found = std::ranges::find(heroes, item.value, &viewmodel::Hero::sprite);
    const bool hero = found != heroes.end();
    draw(scene,
         {Kind::Box,
          {r.x + r.w / 8, r.y + r.h / 8, r.w * 3 / 4, r.h * 3 / 4},
          hero ? 0x82efc1u : 0xffcc83u},
         height);
    label(scene, {Kind::Text, r, 0x16152e, 22, hero ? found->name : item.value}, height);
    return nullptr;
}

struct Table;

// 仅在页面内容变更时创建节点。拖动与吸附只更新根节点的变换，牌面文字不随帧重建。
class HandWheel
{
    struct Card
    {
        ax::Node* group;
        std::uint32_t id;
        float slot;
        float lift;
        float targetSlot;
        float targetLift;
    };

public:
    void attach(ax::Scene& scene, const std::vector<viewmodel::HandCard>& hand)
    {
        auto previous = std::move(mCards);
        mCards.clear();
        for (const auto& card : hand)
        {
            auto* group = ax::Node::create();
            group->setContentSize({204, 247});
            group->setAnchorPoint({0.5f, 0.5f});
            group->setCascadeOpacityEnabled(true);
            scene.addChild(group);
            for (const auto& part : card.face)
            {
                draw(*group, part, 247);
            }
            const auto it = std::ranges::find(previous, card.id, &Card::id);
            const float lift = card.raised ? 1.0f : 0.0f;
            float start = card.slot;
            if (it != previous.end())
            {
                start = it->slot;
            }
            // 循环换边的牌从外沿进入，避免穿越中央。
            if (std::abs(start - card.slot) > 2.1f ||
                (it == previous.end() && !previous.empty() && std::abs(card.slot) > 1.5f))
            {
                start = card.slot * 1.26f;
            }
            mCards.push_back(
                {group, card.id, start, it == previous.end() ? lift : it->lift, card.slot, lift});
            place(mCards.back());
        }
    }

    void update(float dt)
    {
        if (mDragging)
        {
            return;
        }
        const float t = 1.0f - std::exp(-21.0f * dt);
        for (auto& card : mCards)
        {
            if (card.slot == card.targetSlot && card.lift == card.targetLift)
            {
                continue;
            }
            card.slot += (card.targetSlot - card.slot) * t;
            card.lift += (card.targetLift - card.lift) * t;
            if (std::abs(card.targetSlot - card.slot) + std::abs(card.targetLift - card.lift) <
                0.003f)
            {
                card.slot = card.targetSlot;
                card.lift = card.targetLift;
            }
            place(card);
        }
    }

    bool begin(ax::Touch& touch)
    {
        if (mTouch != -1)
        {
            return false;
        }
        mTouch = touch.getID();
        const auto start = touch.getStartLocation();
        mCanDrag =
            mCards.size() > 1 && start.y <= 338 && start.y >= 0 && start.x > 195 && start.x < 1085;
        mSteps = 0;
        return true;
    }

    // 只在跨过半个槽位时更新可见窗口；其余位移跟手，不向战斗提交指令。
    void move(ax::Touch& touch, ax::Scene& scene, Game& game, Table& table);

    void end(ax::Touch& touch, Game& game, bool cancelled)
    {
        const bool drag = mDragging;
        mDragging = false;
        mTouch = -1;
        auto p = touch.getLocation();
        if (cancelled || drag || p.distance(touch.getStartLocation()) >= 24 || p.x < 0 || p.y < 0 ||
            p.x >= 1280 || p.y >= 720)
        {
            return;
        }
        const int x = static_cast<int>(p.x);
        const int y = static_cast<int>(720 - p.y);
        // 吸附途中按当前画面命中，再映射到同一实例的静止位置。
        const Card* hit = nullptr;
        for (const auto& card : mCards)
        {
            if (viewmodel::handPose(card.id, card.slot, card.lift).contains(x, y) &&
                (!hit || card.group->getLocalZOrder() >= hit->group->getLocalZOrder()))
            {
                hit = &card;
            }
        }
        if (hit)
        {
            const auto r = viewmodel::handPose(hit->id, hit->targetSlot, hit->targetLift).rect;
            game.tap(r.x + r.w / 2, r.y + r.h / 2);
            return;
        }
        // 牌尚未移动到的空隙仍是空白，不能选中正要经过的牌。
        for (const auto& card : mCards)
        {
            if (viewmodel::handPose(card.id, card.targetSlot, card.targetLift).contains(x, y))
            {
                game.back();
                return;
            }
        }
        game.tap(x, y);
    }

    bool busy() const
    {
        return mTouch != -1;
    }

private:
    static void place(const Card& card)
    {
        const auto pose = viewmodel::handPose(card.id, card.slot, card.lift);
        const auto& r = pose.rect;
        auto* node = card.group;
        node->setPosition(r.x + r.w * 0.5f, 720 - r.y - r.h * 0.5f);
        node->setScale(r.w / 204.0f, r.h / 247.0f);
        node->setRotation(pose.angle);
        node->setLocalZOrder(300 - static_cast<int>(100 * std::abs(card.slot)));
        const auto opacity = std::clamp(3.0f - std::abs(card.slot), 0.0f, 1.0f);
        node->setOpacity(static_cast<std::uint8_t>(255 * opacity));
    }

    std::vector<Card> mCards;
    int mTouch = -1;
    int mSteps = 0;
    bool mCanDrag = false;
    bool mDragging = false;
};

struct Table
{
    HandWheel wheel;
    CombatMotion motion;
};

constexpr viewmodel::Rect kSkip{1090, 630, 174, 59};

void repaint(ax::Scene& scene, Game& game, Table& table, const viewmodel::Screen* before = nullptr)
{
    auto beats = game.takePlayback();
    const bool animate = before && !before->items.empty() && !beats.empty();
    const auto current = animate ? viewmodel::Screen{} : game.screen();
    const auto& frame = animate ? *before : current;
    table.motion.reset();
    scene.removeAllChildren();
    for (const auto& item : frame.items)
    {
        table.motion.track(item, draw(scene, item));
    }
    table.wheel.attach(scene, frame.hand);
    table.motion.start(scene, std::move(beats));
    if (table.motion.playing())
    {
        draw(scene, {Kind::Box, kSkip, 0x211e40, 0, {}, 220});
        label(scene, {Kind::Text, kSkip, 0xfff2d0, 22, "跳过 >>"});
    }
    else if (animate)
    {
        repaint(scene, game, table);
    }
}

void HandWheel::move(ax::Touch& touch, ax::Scene& scene, Game& game, Table& table)
{
    if (!mCanDrag)
    {
        return;
    }
    const auto delta = touch.getLocation() - touch.getStartLocation();
    if (!mDragging && (std::abs(delta.x) < 18 || std::abs(delta.x) < std::abs(delta.y)))
    {
        return;
    }
    mDragging = true;
    const float offset = -delta.x / 160.0f;
    const int steps = static_cast<int>(std::round(offset));
    if (steps != mSteps)
    {
        if (game.rotateHand(steps - mSteps))
        {
            repaint(scene, game, table);
        }
        mSteps = steps;
    }
    for (auto& card : mCards)
    {
        card.slot = card.targetSlot + steps - offset;
        card.lift = card.targetLift;
        place(card);
    }
}

#if defined(__linux__) && !defined(__ANDROID__)
// 在虚拟显示器上截取真实帧，并走与鼠标相同的点击路径。
void capture(ax::Scene* scene,
             const std::shared_ptr<Game>& game,
             const std::string& dir,
             const std::shared_ptr<Table>& table,
             bool first)
{
    scene->scheduleOnce(
        [scene, game, dir, table, first](float)
        {
            ax::utils::captureScreen(
                [scene, game, dir, table, first](bool ok, std::string_view)
                {
                    if (!ok || !first)
                    {
                        ax::Director::getInstance()->end();
                        return;
                    }
                    game->tap(361, 283);
                    repaint(*scene, *game, *table);
                    capture(scene, game, dir, table, false);
                },
                dir + (first ? "/Map.png" : "/Battle.png"));
        },
        0.45f,
        first ? "map-shot" : "battle-shot");
}
#endif
} // namespace

ax::Scene* makeScene(std::shared_ptr<Game> game, std::string diagnostic)
{
    auto* scene = ax::Scene::create();
    if (!game)
    {
        label(*scene,
              {Kind::Text, {100, 180, 1080, 360}, 0xffd079, 27, "资源加载失败\n" + diagnostic});
        return scene;
    }
    auto table = std::make_shared<Table>();
    repaint(*scene, *game, *table);
    scene->schedule(
        [table, scene, game](float dt)
        {
            viewmodel::Screen before;
            if (game->tick(!table->wheel.busy() && !table->motion.playing(), before))
            {
                repaint(*scene, *game, *table, &before);
            }
            table->wheel.update(dt);
            if (table->motion.update(dt))
            {
                repaint(*scene, *game, *table);
            }
        },
        "hand-motion");
    auto* dispatcher = ax::Director::getInstance()->getEventDispatcher();
    auto* touch = ax::EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [table, scene, game](ax::Touch* tap, ax::Event*)
    {
        if (table->motion.playing())
        {
            const auto at = tap->getLocation();
            if (kSkip.contains(static_cast<int>(at.x), static_cast<int>(720 - at.y)))
            {
                repaint(*scene, *game, *table);
            }
            return false;
        }
        return table->wheel.begin(*tap);
    };
    touch->onTouchMoved = [game, scene, table](ax::Touch* tap, ax::Event*)
    {
        table->wheel.move(*tap, *scene, *game, *table);
    };
    touch->onTouchEnded = [game, scene, table](ax::Touch* tap, ax::Event*)
    {
        table->wheel.move(*tap, *scene, *game, *table);
        const auto before = game->battleFrame();
        table->wheel.end(*tap, *game, false);
        repaint(*scene, *game, *table, &before);
    };
    touch->onTouchCancelled = [game, table](ax::Touch* tap, ax::Event*)
    {
        table->wheel.end(*tap, *game, true);
    };
    dispatcher->addEventListenerWithSceneGraphPriority(touch, scene);
    const auto back = [game, scene, table]()
    {
        if (!table->wheel.busy())
        {
            if (!table->motion.playing())
            {
                game->back();
            }
            repaint(*scene, *game, *table);
        }
    };
    const auto turn = [game, scene, table](int steps)
    {
        if (!table->motion.playing() && !table->wheel.busy() && game->rotateHand(steps))
        {
            repaint(*scene, *game, *table);
            return true;
        }
        return false;
    };
    auto* keys = ax::EventListenerKeyboard::create();
    keys->onKeyReleased = [back, turn](ax::EventKeyboard::KeyCode key, ax::Event*)
    {
        using Key = ax::EventKeyboard::KeyCode;
        if (key == Key::KEY_ESCAPE)
        {
            back();
        }
        else if (key == Key::KEY_LEFT_ARROW || key == Key::KEY_RIGHT_ARROW)
        {
            turn(key == Key::KEY_LEFT_ARROW ? -1 : 1);
        }
    };
    dispatcher->addEventListenerWithSceneGraphPriority(keys, scene);
    auto* mouse = ax::EventListenerMouse::create();
    mouse->onMouseScroll = [turn](ax::EventMouse* event)
    {
        const float delta = event->getScrollY() == 0 ? event->getScrollX() : event->getScrollY();
        return delta != 0 && turn(delta > 0 ? 1 : -1);
    };
    mouse->onMouseDown = [back](ax::EventMouse* event)
    {
        if (event->getMouseButton() != ax::EventMouse::MouseButton::BUTTON_RIGHT)
        {
            return false;
        }
        back();
        return true;
    };
    dispatcher->addEventListenerWithSceneGraphPriority(mouse, scene);
#if defined(__linux__) && !defined(__ANDROID__)
    if (const char* dir = std::getenv("MILK_SCREENSHOTS"))
    {
        capture(scene, game, dir, table, true);
    }
#endif
    return scene;
}
} // namespace milk::presentation

#include "milk/presentation/Scene.hpp"

#include "milk/viewmodel/Game.hpp"

#include "axmol.h"
#include "base/Utils.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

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

void label(ax::Scene& scene, const Item& item)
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
        return;
    }
    node->setOverflow(ax::Label::Overflow::SHRINK);
    node->setColor(color(item.rgb));
    node->setPosition(r.x + r.w * 0.5f, 720 - r.y - r.h * 0.5f);
    scene.addChild(node);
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

void draw(ax::Scene& scene, const Item& item)
{
    const auto& r = item.rect;
    if (r.w <= 0 || r.h <= 0)
    {
        return;
    }
    if (item.kind == Kind::Text)
    {
        label(scene, item);
        return;
    }
    if (item.kind == Kind::Box)
    {
        const auto rgb = color(item.rgb);
        auto* node =
            ax::LayerColor::create({rgb.r, rgb.g, rgb.b, static_cast<std::uint8_t>(item.opacity)},
                                   r.w,
                                   r.h);
        node->setPosition(r.x, 720 - r.y - r.h);
        scene.addChild(node);
        return;
    }
    if (auto* node = image(item))
    {
        const auto size = node->getContentSize();
        node->getTexture()->setAliasTexParameters();
        node->setScale(std::min(r.w / size.width, r.h / size.height));
        node->setPosition(r.x + r.w * 0.5f, 720 - r.y - r.h * 0.5f);
        node->setOpacity(static_cast<std::uint8_t>(item.opacity));
        scene.addChild(node);
        return;
    }
    if (item.value == "arena" || item.value == "tower")
    {
        return;
    }
    // 缺图时保留可见战位与图标提示，文字、点击区域及规则不依赖素材。
    const auto& heroes = viewmodel::kHeroes;
    const auto found = std::ranges::find(heroes, item.value, &viewmodel::Hero::sprite);
    const bool hero = found != heroes.end();
    draw(scene,
         {Kind::Box,
          {r.x + r.w / 8, r.y + r.h / 8, r.w * 3 / 4, r.h * 3 / 4},
          hero ? 0x82efc1u : 0xffcc83u});
    label(scene, {Kind::Text, r, 0x16152e, 22, hero ? found->name : item.value});
}

void repaint(ax::Scene& scene, const Game& game)
{
    scene.removeAllChildren();
    const auto frame = game.screen();
    for (const auto& item : frame.items)
    {
        draw(scene, item);
    }
}

#if defined(__linux__) && !defined(__ANDROID__)
// 在虚拟显示器上截取真实帧，并走与鼠标相同的点击路径。
void capture(ax::Scene* scene,
             const std::shared_ptr<Game>& game,
             const std::string& dir,
             bool first)
{
    scene->scheduleOnce(
        [scene, game, dir, first](float)
        {
            ax::utils::captureScreen(
                [scene, game, dir, first](bool ok, std::string_view)
                {
                    if (!ok || !first)
                    {
                        ax::Director::getInstance()->end();
                        return;
                    }
                    game->tap(361, 283);
                    repaint(*scene, *game);
                    capture(scene, game, dir, false);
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
    repaint(*scene, *game);
    auto* dispatcher = ax::Director::getInstance()->getEventDispatcher();
    auto* touch = ax::EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [](ax::Touch*, ax::Event*)
    {
        return true;
    };
    touch->onTouchEnded = [game, scene](ax::Touch* tap, ax::Event*)
    {
        const auto p = tap->getLocation();
        if (p.distance(tap->getStartLocation()) < 32 && p.x >= 0 && p.y >= 0 && p.x < 1280 &&
            p.y < 720)
        {
            game->tap(static_cast<int>(p.x), static_cast<int>(720 - p.y));
            repaint(*scene, *game);
        }
    };
    dispatcher->addEventListenerWithSceneGraphPriority(touch, scene);
    const auto back = [game, scene]()
    {
        game->back();
        repaint(*scene, *game);
    };
    auto* keys = ax::EventListenerKeyboard::create();
    keys->onKeyReleased = [back](ax::EventKeyboard::KeyCode key, ax::Event*)
    {
        if (key == ax::EventKeyboard::KeyCode::KEY_ESCAPE)
        {
            back();
        }
    };
    dispatcher->addEventListenerWithSceneGraphPriority(keys, scene);
    auto* mouse = ax::EventListenerMouse::create();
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
        capture(scene, game, dir, true);
    }
#endif
    return scene;
}
} // namespace milk::presentation

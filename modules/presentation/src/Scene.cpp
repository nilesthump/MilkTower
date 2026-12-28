#include "milk/presentation/Scene.hpp"

#include "CombatMotion.hpp"
#include "SoundStage.hpp"
#include "Visuals.hpp"
#include "milk/presentation/ClientPlan.hpp"
#include "milk/viewmodel/Client.hpp"
#include "milk/viewmodel/Game.hpp"

#include "axmol.h"
#include "base/Utils.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace milk::presentation
{
namespace
{
using viewmodel::Action;
using viewmodel::Client;
using viewmodel::Item;
using viewmodel::Kind;
using viewmodel::Screen;

Point displayPoint(ax::Touch& touch)
{
    const auto p = touch.getLocation();
    return {p.x, 720.f - p.y};
}

void apply(ax::Node& layer, const Transform& t)
{
    layer.setPosition(t.x, 720.f - t.y - 720.f * t.scale);
    layer.setScale(t.scale);
}

Viewport viewport(const Layout& layout)
{
    auto* director = ax::Director::getInstance();
    const auto area = director->getSafeAreaRect();
    const auto top = 720.f - area.origin.y - area.size.height;
    return fitViewport(layout,
                       {static_cast<int>(std::ceil(area.origin.x)),
                        static_cast<int>(std::ceil(top)),
                        static_cast<int>(std::floor(area.size.width)),
                        static_cast<int>(std::floor(area.size.height))},
                       director->getRenderView()->getScaleX());
}

bool overlay(const Screen& screen)
{
    return screen.overlayStart < screen.items.size();
}

bool worldItem(const Item& item)
{
    // 顶部单机生命栏属于 HUD；脚下标牌和影子必须与世界锚点同步。
    return (item.actor >= 0 && item.rect.y > 70) ||
           (item.rect.w == 1280 && item.rect.h == 720 && item.rect.x == 0 && item.rect.y == 0);
}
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
    void attach(ax::Node& scene, const Visuals& art, const std::vector<viewmodel::HandCard>& hand)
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
                art.draw(*group, part, 247);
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

    bool begin(ax::Touch& touch, Point start, bool mayDrag)
    {
        if (mTouch != -1)
        {
            return false;
        }
        mTouch = touch.getID();
        mCanDrag = mayDrag && mCards.size() > 1 && start.y >= 382 && start.y < 720 &&
                   start.x > 195 && start.x < 1085;
        mSteps = 0;
        return true;
    }

    void move(ax::Touch& touch, Client& client, const Layout& layout, float scale)
    {
        if (!mCanDrag)
        {
            return;
        }
        const auto delta = touch.getLocation() - touch.getStartLocation();
        if (!mDragging &&
            (std::abs(delta.x) < layout.swipe * scale || std::abs(delta.x) < std::abs(delta.y)))
        {
            return;
        }
        mDragging = true;
        const float offset = -delta.x / (185.f * scale);
        const int steps = static_cast<int>(std::round(offset));
        if (mSteps != steps)
        {
            client.rotateHand(steps - mSteps);
            mSteps = steps;
        }
        for (auto& card : mCards)
        {
            card.slot = card.targetSlot + steps - offset;
            card.lift = card.targetLift;
            place(card);
        }
    }

    void end(ax::Touch& touch, Client& game, Point p, bool cancelled, SoundStage& sound)
    {
        const bool drag = mDragging;
        mDragging = false;
        mTouch = -1;
        if (cancelled || drag || touch.getLocation().distance(touch.getStartLocation()) >= 24 ||
            p.x < 0 || p.y < 0 || p.x >= 1280 || p.y >= 720)
        {
            return;
        }
        const int x = static_cast<int>(p.x);
        const int y = static_cast<int>(p.y);
        // 演出期间转盘仍绘制在弹窗下方，弹窗坐标不能再次按底牌位置换算。
        if (overlay(game.screen()))
        {
            game.tap(x, y);
            return;
        }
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
            sound.play("deal", .69f);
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
        if (std::ranges::any_of(game.screen().buttons,
                                [&](const auto& b)
                                {
                                    return b.contains(x, y);
                                }))
        {
            sound.play("pick", .42f);
        }
        game.tap(x, y);
    }

    bool busy() const
    {
        return mTouch != -1;
    }

    bool dragging() const
    {
        return mDragging;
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

// 根场景从不因换层销毁。四个常驻容器明确分隔战场、页面、模态焦点和系统状态。
class Table
{
    struct Batch
    {
        Screen before;
        std::vector<viewmodel::Beat> beats;
        viewmodel::Ambience destination;
    };

public:
    Table(ax::Scene& scene, std::shared_ptr<Client> client, ClientPlan plan, UpdateSource updates)
        : mClient(std::move(client)),
          mArt(std::make_shared<Visuals>(std::move(plan))),
          mUpdates(std::move(updates))
    {
        for (auto* node : {mWorld, mPage, mOverlay, mSystem})
        {
            scene.addChild(node);
        }
        mSystem->addChild(mBar);
        mSystem->addChild(mPeek);
        mSystem->addChild(mSpinner);
        mArt->draw(*mSpinner, {Kind::Box, {507, 319, 266, 78}, 0x16152e, 0, {}, 240});
        mArt->draw(*mSpinner, {Kind::Text, {507, 319, 266, 78}, 0xfff2d0, 24, "加载中"});
        resize();
        prepare();
    }

    void update(float dt)
    {
        resize();
        // 普通点按在同一个显示版本完成。拖动只改变本地手牌窗口，可以连续接收更新。
        if ((!mWheel.busy() || mWheel.dragging()) && mClient->poll())
        {
            accept();
        }
        if (mLoading && mArt->ready())
        {
            paint();
        }
        if (!mLoading)
        {
            mWheel.update(dt);
            const bool catchUp = mBatches.size() > 1;
            if (mMotion.update(dt * ((mFast || catchUp) ? mArt->plan().timing.fast : 1.f)))
            {
                finish(false);
            }
        }
        if (mUpdates.poll() && !mLoading && mClient->screen().startMap)
        {
            paintOverlay();
        }
        mSound.update(dt);
        mArt->collect();
    }

    bool begin(ax::Touch& touch)
    {
        if (mLoading || mWheel.busy() || mPeeking)
        {
            return false;
        }
        const auto& latest = mClient->screen();
        const auto p = displayPoint(touch);
        const auto hud = mViewport.page.unproject(p);
        if (mMotion.playing() && !overlay(latest))
        {
            return playbackTouch(hud);
        }
        const bool mayDrag = std::ranges::any_of(latest.buttons,
                                                 [](const auto& button)
                                                 {
                                                     return button.action == Action::Select;
                                                 });
        return mWheel.begin(touch, hud, mayDrag);
    }

    void move(ax::Touch& touch)
    {
        if (!mPeeking && !mLoading && mWheel.busy())
        {
            mWheel.move(touch, *mClient, mArt->plan().layout, mViewport.page.scale);
        }
    }

    void end(ax::Touch& touch, bool cancelled)
    {
        if (mPeeking)
        {
            closePeek();
            return;
        }
        if (!mWheel.busy())
        {
            return;
        }
        move(touch);
        const auto& screen = mClient->screen();
        const auto mapped = mapTap(mViewport, screen, displayPoint(touch));
        const bool click = !cancelled && !mLoading && mapped &&
                           touch.getLocation().distance(touch.getStartLocation()) < 24;
        const bool adjust = click && localControl(screen, *mapped);
        mWheel.end(touch,
                   *mClient,
                   mapped.value_or(Point{}),
                   cancelled || mLoading || !mapped || adjust,
                   mSound);
        if (adjust)
        {
            paintOverlay();
        }
    }

    void back()
    {
        if (mPeeking)
        {
            closePeek();
        }
        else if (!mLoading && !mWheel.busy())
        {
            if (mUpdates.close())
            {
                paintOverlay();
                return;
            }
            if (mMotion.playing() && !overlay(mClient->screen()))
            {
                finish(true);
            }
            else
            {
                mClient->back();
            }
        }
    }

    bool turn(int steps)
    {
        if (mLoading || mMotion.playing() || mWheel.busy() || overlay(mClient->screen()))
        {
            return false;
        }
        mClient->rotateHand(steps);
        return true;
    }

private:
    bool localControl(const Screen& screen, Point point)
    {
        const auto x = static_cast<int>(point.x);
        const auto y = static_cast<int>(point.y);
        if (screen.audioPanel)
        {
            return mSound.adjust(x, y);
        }
        if (!screen.startMap || overlay(screen))
        {
            return false;
        }
        const auto action = mUpdates.tap(x, y);
        if (action == UpdateAction::Download && !ax::Application::getInstance()->openURL(
                                                    "https://nilesthump.github.io/MilkTower/#play"))
        {
            mUpdates.downloadFailed();
        }
        return action != UpdateAction::Pass;
    }

    void resize()
    {
        mViewport = viewport(mArt->plan().layout);
        apply(*mWorld, mViewport.world);
        apply(*mPage, mViewport.page);
        apply(*mOverlay, mViewport.overlay);
        apply(*mSystem, mViewport.page);
    }

    const Screen& frame() const
    {
        return mBatches.empty() ? mClient->screen() : mBatches.front().before;
    }

    void accept()
    {
        const auto& screen = mClient->screen();
        const bool hasBatch = !mClient->before().items.empty() && !mClient->beats().empty();
        if (hasBatch)
        {
            mBatches.push_back({mClient->before(), mClient->beats(), screen.ambience});
        }
        // 存档完成可能在最后一击播放期间再次发布结算页。以队尾目标判断是否真的切换页面。
        if (!mBatches.empty() &&
            discardPlayback(mBatches.size(), mBatches.back().destination, screen))
        {
            finish(true);
            return;
        }
        if (mMotion.playing())
        {
            paintOverlay();
            return;
        }
        prepare();
    }

    void prepare()
    {
        mArt->prepare(frame());
        mLoading = !mArt->ready();
        mSpinner->setVisible(mLoading);
        if (!mLoading)
        {
            paint();
        }
    }

    void finish(bool skip)
    {
        if (skip)
        {
            mSound.skip();
            mBatches.clear();
        }
        else if (!mBatches.empty())
        {
            mBatches.pop_front();
        }
        mMotion.reset();
        closePeek();
        mBar->removeAllChildren();
        prepare();
    }

    void paint()
    {
        mLoading = false;
        mSpinner->setVisible(false);
        mMotion.reset();
        mWorld->removeAllChildren();
        mPage->removeAllChildren();
        const auto& screen = frame();
        mSound.show(screen);
        for (std::size_t i = 0; i < std::min(screen.items.size(), screen.overlayStart); ++i)
        {
            const auto& item = screen.items[i];
            auto& owner = worldItem(item) ? *mWorld : *mPage;
            mMotion.track(item, mArt->draw(owner, item));
        }
        mWheel.attach(*mPage, *mArt, screen.hand);
        auto beats =
            mBatches.empty() ? std::vector<viewmodel::Beat>{} : std::move(mBatches.front().beats);
        mMotion.start(*mWorld, std::move(beats), mArt->plan());
        if (!mBatches.empty() && !mMotion.playing())
        {
            finish(true);
            return;
        }
        paintOverlay();
    }

    void paintOverlay()
    {
        const auto& current = mClient->screen();
        mOverlay->removeAllChildren();
        for (std::size_t i = current.overlayStart; i < current.items.size(); ++i)
        {
            mArt->draw(*mOverlay, current.items[i]);
        }
        if (current.audioPanel)
        {
            std::vector<Item> controls;
            mSound.controls(controls);
            for (const auto& item : controls)
            {
                mArt->draw(*mOverlay, item);
            }
        }
        mBar->removeAllChildren();
        if (current.startMap && !overlay(current))
        {
            std::vector<Item> items;
            mUpdates.draw(items);
            for (const auto& item : items)
            {
                mArt->draw(*mBar, item);
            }
        }
        else
        {
            (void)mUpdates.close();
        }
        if (mMotion.playing() && !overlay(current))
        {
            for (const auto& control : mArt->plan().toolbar)
            {
                const auto caption =
                    control.action == Interaction::Speed && mFast ? "正常" : control.label;
                mArt->draw(*mBar, {Kind::Box, control.rect, 0x211e40, 0, {}, 220});
                mArt->draw(*mBar, {Kind::Text, control.rect, 0xfff2d0, 22, caption});
            }
        }
    }

    bool playbackTouch(Point p)
    {
        const int x = static_cast<int>(std::floor(p.x));
        const int y = static_cast<int>(std::floor(p.y));
        switch (playbackInput(mArt->plan(), mClient->screen(), x, y))
        {
            case Interaction::Speed:
                mFast = !mFast;
                paintOverlay();
                return false;
            case Interaction::Skip:
                finish(true);
                return false;
            case Interaction::Inspect:
                mClient->tap(x, y);
                return false;
            case Interaction::Ignore:
                break;
        }
        // 播放时按住旧手牌只看说明，不向逻辑线程提交已经失效的牌实例。
        for (auto it = frame().hand.rbegin(); it != frame().hand.rend(); ++it)
        {
            if (viewmodel::handPose(it->id, it->slot, it->raised ? 1.f : 0.f).contains(x, y))
            {
                mPeek->setScale(1.4f);
                mPeek->setPosition(497, 287);
                for (const auto& part : it->face)
                {
                    mArt->draw(*mPeek, part, 247);
                }
                mPeeking = true;
                return true;
            }
        }
        return false;
    }

    void closePeek()
    {
        mPeeking = false;
        mPeek->removeAllChildren();
    }

    std::shared_ptr<Client> mClient;
    std::shared_ptr<Visuals> mArt;
    ax::Node* mWorld = ax::Node::create();
    ax::Node* mPage = ax::Node::create();
    ax::Node* mOverlay = ax::Node::create();
    ax::Node* mSystem = ax::Node::create();
    ax::Node* mBar = ax::Node::create();
    ax::Node* mPeek = ax::Node::create();
    ax::Node* mSpinner = ax::Node::create();
    UpdatePanel mUpdates;
    HandWheel mWheel;
    SoundStage mSound{mArt->plan()};
    CombatMotion mMotion{mSound};
    Viewport mViewport{};
    std::deque<Batch> mBatches;
    bool mLoading = false;
    bool mFast = false;
    bool mPeeking = false;
};

void bindInputs(ax::Scene* scene, const std::shared_ptr<Table>& table)
{
    scene->schedule(
        [table](float dt)
        {
            table->update(dt);
        },
        "client-frame");
    auto* dispatcher = ax::Director::getInstance()->getEventDispatcher();
    auto* touch = ax::EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [table](ax::Touch* tap, ax::Event*)
    {
        return table->begin(*tap);
    };
    touch->onTouchMoved = [table](ax::Touch* tap, ax::Event*)
    {
        table->move(*tap);
    };
    touch->onTouchEnded = [table](ax::Touch* tap, ax::Event*)
    {
        table->end(*tap, false);
    };
    touch->onTouchCancelled = [table](ax::Touch* tap, ax::Event*)
    {
        table->end(*tap, true);
    };
    dispatcher->addEventListenerWithSceneGraphPriority(touch, scene);
    auto* keys = ax::EventListenerKeyboard::create();
    keys->onKeyReleased = [table](ax::EventKeyboard::KeyCode key, ax::Event*)
    {
        using Key = ax::EventKeyboard::KeyCode;
        if (key == Key::KEY_ESCAPE)
        {
            table->back();
        }
        else if (key == Key::KEY_LEFT_ARROW || key == Key::KEY_RIGHT_ARROW)
        {
            table->turn(key == Key::KEY_LEFT_ARROW ? -1 : 1);
        }
    };
    dispatcher->addEventListenerWithSceneGraphPriority(keys, scene);
    auto* mouse = ax::EventListenerMouse::create();
    mouse->onMouseScroll = [table](ax::EventMouse* event)
    {
        const float delta = event->getScrollY() == 0 ? event->getScrollX() : event->getScrollY();
        return delta != 0 && table->turn(delta > 0 ? 1 : -1);
    };
    mouse->onMouseDown = [table](ax::EventMouse* event)
    {
        if (event->getMouseButton() != ax::EventMouse::MouseButton::BUTTON_RIGHT)
        {
            return false;
        }
        table->back();
        return true;
    };
    dispatcher->addEventListenerWithSceneGraphPriority(mouse, scene);
}
#if defined(__linux__) && !defined(__ANDROID__)
// 在虚拟显示器上截取真实帧，并走与鼠标相同的点击路径。
void capture(ax::Scene* scene,
             const std::shared_ptr<Client>& game,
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
                    capture(scene, game, dir, table, false);
                },
                dir + (first ? "/Map.png" : "/Battle.png"));
        },
        0.45f,
        first ? "map-shot" : "battle-shot");
}
#endif
} // namespace

ax::Scene* makeScene(std::shared_ptr<Client> game, std::string diagnostic, UpdateSource updates)
{
    auto* scene = ax::Scene::create();
    auto* files = ax::FileUtils::getInstance();
#if defined(__ANDROID__)
    constexpr auto platform = "android";
#else
    constexpr auto platform = "desktop";
#endif
    auto config = parseClientPlan(files->getStringFromFile("ui/client.json"), platform);
    if (auto* error = std::get_if<std::string>(&config); game && error)
    {
        diagnostic = *error;
        game.reset();
    }
    if (game && !files->isFileExist(std::get<ClientPlan>(config).font))
    {
        diagnostic = std::get<ClientPlan>(config).font;
        game.reset();
    }
    if (!game)
    {
        if (!files->isFileExist("fonts/Tower.otf") ||
            !label(
                *scene,
                {Kind::Text, {100, 180, 1080, 360}, 0xffd079, 27, "资源加载失败\n" + diagnostic}))
        {
            if (auto* fallback =
                    ax::Label::createWithSystemFont("Missing assets: " + diagnostic, "Arial", 24))
            {
                fallback->setPosition(640, 360);
                scene->addChild(fallback);
            }
        }
        return scene;
    }
    auto table = std::make_shared<Table>(*scene,
                                         game,
                                         std::get<ClientPlan>(std::move(config)),
                                         std::move(updates));
    bindInputs(scene, table);
#if defined(__linux__) && !defined(__ANDROID__)
    if (const char* dir = std::getenv("MILK_SCREENSHOTS"))
    {
        capture(scene, game, dir, table, true);
    }
#endif
    return scene;
}
} // namespace milk::presentation

#include "Visuals.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>

namespace milk::presentation
{
namespace
{
using viewmodel::Item;
using viewmodel::Kind;
ax::Color3B color(std::uint32_t rgb)
{
    return {static_cast<std::uint8_t>(rgb >> 16),
            static_cast<std::uint8_t>(rgb >> 8),
            static_cast<std::uint8_t>(rgb)};
}

ax::TextureCache& textures()
{
    return *ax::Director::getInstance()->getTextureCache();
}
} // namespace

Visuals::Visuals(ClientPlan plan)
    : mPlan(std::move(plan))
{
}

const ClientPlan& Visuals::plan() const
{
    return mPlan;
}

void Visuals::prepare(const viewmodel::Screen& screen)
{
    if (screen.portraits)
    {
        mFallback = screen.portraits;
    }
    std::map<Scope, Residency::Files> active;
    const auto add = [&](const Item& item)
    {
        if (item.kind == Kind::Sprite)
        {
            const auto it = mPlan.pictures.find(item.value);
            if (it != mPlan.pictures.end())
            {
                active[it->second.scope].insert(it->second.file);
            }
        }
    };
    std::ranges::for_each(screen.items, add);
    for (const auto& card : screen.hand)
    {
        std::ranges::for_each(card.face, add);
    }
    for (const auto& [id, picture] : mPlan.pictures)
    {
        if (picture.scope == Scope::Process || (id == "tower" && screen.battle))
        {
            active[picture.scope].insert(picture.file);
        }
    }
    for (const auto scope :
         {Scope::Process, Scope::Run, Scope::Chapter, Scope::Encounter, Scope::Effect})
    {
        for (const auto& file : mTextures.replace(scope, active[scope]))
        {
            // Axmol 后台解码，在主线程提交纹理。回调不捕获屏幕、节点或页面。
            textures().addImageAsync(file,
                                     [weak = weak_from_this(), file](ax::Texture2D* texture)
                                     {
                                         if (auto owner = weak.lock())
                                         {
                                             const std::size_t bytes =
                                                 texture ? static_cast<std::size_t>(
                                                               texture->getPixelsWide()) *
                                                               texture->getPixelsHigh() * 4
                                                         : 0;
                                             owner->mTextures.complete(file, bytes);
                                             owner->mNeedsCollection = true;
                                         }
                                     });
        }
    }
    mNeedsCollection = true;
}

bool Visuals::ready() const
{
    return mTextures.settled();
}

void Visuals::collect()
{
    if (!mNeedsCollection)
    {
        return;
    }
    mNeedsCollection = false;
    Residency::Files pinned;
    for (const auto& [id, picture] : mPlan.pictures)
    {
        auto* texture = textures().getTextureForKey(picture.file);
        if (texture && texture->getReferenceCount() > 1)
        {
            pinned.insert(picture.file);
        }
    }
    for (const auto& file : mTextures.trim(mPlan.layout.budget, pinned))
    {
        textures().removeTextureForKey(file);
    }
}

ax::Sprite* Visuals::image(const std::string& id) const
{
    const auto it = mPlan.pictures.find(id);
    if (it == mPlan.pictures.end())
    {
        return nullptr;
    }
    const auto& picture = it->second;
    auto* texture =
        mTextures.available(picture.file) ? textures().getTextureForKey(picture.file) : nullptr;
    if (!texture && mFallback)
    {
        // 本地皮肤优先。仅对缺失的已知角色使用经过校验的静态补图。
        const auto& heroes = viewmodel::kHeroes;
        const auto found = std::ranges::find(heroes, id, &viewmodel::Hero::sprite);
        if (found != heroes.end())
        {
            const auto& data = mFallback->pixels[found - heroes.begin()];
            const auto key = "milk/compatibility/" + id;
            texture = textures().getTextureForKey(key);
            if (!texture && data.size() == application::Portraits::kBytes)
            {
                constexpr auto side = application::Portraits::kSide;
                auto* raw = new ax::Image;
                if (raw->initWithRawData(reinterpret_cast<const std::uint8_t*>(data.data()),
                                         data.size(),
                                         side,
                                         side,
                                         8,
                                         true))
                {
                    texture = textures().addImage(raw, key);
                }
                raw->release();
            }
        }
    }
    if (!texture)
    {
        return id == "arena" ? image("tower") : nullptr;
    }
    ax::Sprite* node = nullptr;
    if (picture.region)
    {
        const auto& r = *picture.region;
        if (r.x + r.w > texture->getPixelsWide() || r.y + r.h > texture->getPixelsHigh())
        {
            return nullptr;
        }
        node = ax::Sprite::createWithTexture(texture, ax::Rect(r.x, r.y, r.w, r.h));
    }
    else
    {
        node = ax::Sprite::createWithTexture(texture);
    }
    if (node)
    {
        node->setFlippedX(picture.flip);
    }
    return node;
}
ax::Label* label(ax::Node& scene, const Item& item, int height, const std::string& font)
{
    const auto& r = item.rect;
    auto* node = ax::Label::createWithTTF(item.value,
                                          font,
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
ax::Node* Visuals::draw(ax::Node& scene, const Item& item, int height) const
{
    const auto& r = item.rect;
    if (r.w <= 0 || r.h <= 0)
    {
        return nullptr;
    }
    if (item.kind == Kind::Text)
    {
        auto localized = item;
        localized.value = mPlan.translate(item.value);
        return label(scene, localized, height, mPlan.font);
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
    if (auto* node = image(item.value))
    {
        const auto size = node->getContentSize();
        node->getTexture()->setAliasTexParameters();
        node->setScale(std::min(r.w / size.width, r.h / size.height));
        if (item.part == viewmodel::ActorPart::Body)
        {
            const auto& picture = mPlan.pictures.at(item.value);
            node->setAnchorPoint({0.5f, 1.f - picture.contactY});
            node->setPosition(r.x + r.w * 0.5f, height - r.y - r.h);
        }
        else
        {
            node->setPosition(r.x + r.w * 0.5f, height - r.y - r.h * 0.5f);
        }
        node->setOpacity(static_cast<std::uint8_t>(item.opacity));
        scene.addChild(node);
        return node;
    }
    // 可选插图缺失时保留底层的通用效果图标。
    if (item.value == "arena" || item.value == "tower" || item.value.starts_with("card."))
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
    label(scene,
          {Kind::Text, r, 0x16152e, 22, hero ? found->name : item.value},
          height,
          mPlan.font);
    return nullptr;
}
} // namespace milk::presentation

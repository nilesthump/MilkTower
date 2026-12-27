#pragma once

#include "milk/presentation/ClientPlan.hpp"

#include "axmol.h"

#include <memory>
#include <string>

namespace milk::presentation
{
/// 只在渲染线程使用。图形对象留在 Axmol 纹理缓存，回调仅更新账本。
class Visuals final : public std::enable_shared_from_this<Visuals>
{
public:
    explicit Visuals(ClientPlan plan);
    [[nodiscard]] const ClientPlan& plan() const;
    void prepare(const viewmodel::Screen& screen);
    [[nodiscard]] bool ready() const;
    void collect();
    ax::Node* draw(ax::Node& parent, const viewmodel::Item& item, int height = 720) const;

private:
    ax::Sprite* image(const std::string& id) const;
    std::shared_ptr<const application::Portraits> mFallback;
    ClientPlan mPlan;
    Residency mTextures;
    bool mNeedsCollection = false;
};

ax::Label* label(ax::Node& scene,
                 const viewmodel::Item& item,
                 int height = 720,
                 const std::string& font = "fonts/Tower.otf");
} // namespace milk::presentation

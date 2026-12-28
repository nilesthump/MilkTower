#pragma once

#include "milk/presentation/UpdatePanel.hpp"
#include "milk/viewmodel/Client.hpp"

#include <memory>
#include <string>

namespace ax
{
class Scene;
}

namespace milk::presentation
{
/// 在 Axmol 主线程创建自动释放的场景。装配失败时显示可读诊断，不尝试开局。
ax::Scene* makeScene(std::shared_ptr<viewmodel::Client> game,
                     std::string diagnostic,
                     UpdateSource updates = {});
} // namespace milk::presentation

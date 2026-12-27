#pragma once

#include "milk/viewmodel/Game.hpp"

#include <memory>
#include <string>

namespace ax
{
class Scene;
}

namespace milk::presentation
{
/// 在 Axmol 主线程创建自动释放的场景。装配失败时显示可读诊断，不尝试开局。
ax::Scene* makeScene(std::shared_ptr<viewmodel::Game> game, std::string diagnostic);
} // namespace milk::presentation

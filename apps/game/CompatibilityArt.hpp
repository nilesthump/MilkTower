#pragma once
#include "milk/viewmodel/Game.hpp"

#include <filesystem>

namespace milk::game
{
void attachArt(viewmodel::Game& game, const std::filesystem::path& cache);
}

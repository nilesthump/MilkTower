#include "CompatibilityArt.hpp"

#include "milk/application/Portraits.hpp"

#include "axmol.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>

namespace milk::game
{
namespace
{
using application::Portraits;
namespace fs = std::filesystem;
std::string pixels(const std::string& name)
{
    // 只解码安装时随包分发的图像。等比例缩小并居中，网络内容永远不进入文件解码器。
    ax::Image source;
    if (!ax::FileUtils::getInstance()->isFileExist(name) || !source.initWithImageFile(name) ||
        source.getPixelFormat() != ax::backend::PixelFormat::RGBA8)
    {
        return {};
    }
    const auto w = source.getWidth(), h = source.getHeight();
    if (w <= 0 || h <= 0 || source.getDataLen() < 4LL * w * h)
    {
        return {};
    }
    constexpr int side = Portraits::kSide;
    const int width = std::max(1, side * w / std::max(w, h)),
              height = std::max(1, side * h / std::max(w, h));
    std::string data(Portraits::kBytes, 0);
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            auto* pixel = source.getData() + 4 * ((y * h / height) * w + x * w / width);
            auto* out =
                data.data() + 4 * ((y + (side - height) / 2) * side + x + (side - width) / 2);
            for (int c = 0; c < 3; ++c)
            {
                out[c] = static_cast<char>(
                    source.hasPremultipliedAlpha() ? pixel[c] : pixel[c] * pixel[3] / 255);
            }
            out[3] = static_cast<char>(pixel[3]);
        }
    }
    return data;
}
bool save(const fs::path& cache, const Portraits& set)
{
    const auto bytes = set.offer(31);
    auto temp = cache;
    temp += ".part";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out)
    {
        return false;
    }
    std::error_code error;
    fs::rename(temp, cache, error);
    return !error;
}
} // namespace
void attachArt(viewmodel::Game& game, const fs::path& cache)
{
    Portraits art;
    for (std::size_t i = 0; i < viewmodel::kHeroes.size(); ++i)
    {
        art.pixels[i] = pixels(std::string("art/heroes/") + viewmodel::kHeroes[i].sprite + ".png");
    }
    std::error_code ignored;
    if (art.missing() && fs::file_size(cache, ignored) <= Portraits::kBytes * 5 + 128 && !ignored)
    {
        std::ifstream file(cache, std::ios::binary);
        std::string data{std::istreambuf_iterator<char>(file), {}};
        if (auto fallback = Portraits::read(data))
        {
            art.fill(*fallback);
        }
    }
    game.art(std::move(art),
             [cache](const auto& set)
             {
                 return save(cache, set);
             });
}
} // namespace milk::game

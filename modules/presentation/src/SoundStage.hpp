#pragma once

#include "milk/presentation/ClientPlan.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace milk::presentation
{
/// 随根场景存在，只在 Axmol 主线程使用。音量与播放进度都不进入远征存档。
class SoundStage
{
public:
    explicit SoundStage(const ClientPlan& plan);
    void show(const viewmodel::Screen& screen);
    void update(float dt);
    void play(const std::string& key, float volume, bool combat = false);
    void skip();
    bool adjust(int x, int y);
    void controls(std::vector<viewmodel::Item>& items) const;

private:
    std::map<std::string, std::string> mFiles;
    std::optional<viewmodel::Ambience> mPrevious;
    bool mOnline = false;
    int mMusic = 3;
    int mEffects = 3;
    std::string mTheme;
    int mPlaying = -1;
    int mOutgoing = -1;
    float mFade = 0;
    std::vector<int> mCues;
};
} // namespace milk::presentation

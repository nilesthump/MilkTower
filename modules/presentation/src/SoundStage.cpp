#include "SoundStage.hpp"

#if defined(MILK_PLAY_AUDIO)
#include "audio/AudioEngine.h"
#include "base/UserDefault.h"
#include "platform/FileUtils.h"
#endif

#include <algorithm>
#include <utility>

namespace milk::presentation
{
using viewmodel::Ambience;
namespace
{
constexpr viewmodel::Rect kMusic{360, 132, 244, 56};
constexpr viewmodel::Rect kEffects{676, 132, 244, 56};

#if defined(MILK_PLAY_AUDIO)
using Engine = ax::AudioEngine;
constexpr auto kMusicPref = "musicLevel";
constexpr auto kEffectsPref = "effectsLevel";
void stop(int& id)
{
    if (id != Engine::INVALID_AUDIO_ID)
    {
        Engine::stop(std::exchange(id, Engine::INVALID_AUDIO_ID));
    }
}
#endif
} // namespace

SoundStage::SoundStage(const ClientPlan& plan)
{
#if defined(MILK_PLAY_AUDIO)
    auto* settings = ax::UserDefault::getInstance();
    mMusic = std::clamp(settings->getIntegerForKey(kMusicPref, 3), 0, 4);
    mEffects = std::clamp(settings->getIntegerForKey(kEffectsPref, 3), 0, 4);
    for (const auto& [key, file] : plan.audio)
    {
        if (ax::FileUtils::getInstance()->isFileExist(file))
        {
            mFiles.emplace(key, file);
            if (file.ends_with(".wav"))
            {
                Engine::preload(file);
            }
        }
    }
#endif
}

void SoundStage::show(const viewmodel::Screen& screen)
{
    const auto mood = screen.ambience;
    if (screen.online && !mOnline)
    {
        play("join", .8f);
    }
    mOnline = screen.online;
    if (mPrevious == mood)
    {
        return;
    }
    if (mood == Ambience::Victory || mood == Ambience::Reward)
    {
        play("win", .88f);
    }
    else if (mood == Ambience::Defeat)
    {
        play("lose", .88f);
    }
    else if (mood == Ambience::Battle || mood == Ambience::Boss)
    {
        play("deal", .65f);
    }
    mPrevious = mood;
#if defined(MILK_PLAY_AUDIO)
    auto file = mFiles.find(themeFor(mood));
    if (file == mFiles.end())
    {
        file = mFiles.find("map");
    }
    if (file == mFiles.end() || file->second == mTheme)
    {
        return;
    }
    stop(mOutgoing);
    mOutgoing = mPlaying;
    mPlaying = Engine::play2d(file->second, true, 0.f);
    mTheme = file->second;
    mFade = 0;
#endif
}

void SoundStage::update(float dt)
{
#if defined(MILK_PLAY_AUDIO)
    if (mFade >= 1.f)
    {
        return;
    }
    mFade = std::min(1.f, mFade + dt / .42f);
    const float gain = .13f * mMusic;
    if (mPlaying != Engine::INVALID_AUDIO_ID)
    {
        Engine::setVolume(mPlaying, gain * mFade);
    }
    if (mOutgoing != Engine::INVALID_AUDIO_ID)
    {
        Engine::setVolume(mOutgoing, gain * (1.f - mFade));
        if (mFade >= 1.f)
        {
            stop(mOutgoing);
        }
    }
#endif
}

void SoundStage::play(const std::string& key, float volume, bool combat)
{
#if defined(MILK_PLAY_AUDIO)
    const auto file = mFiles.find(key);
    if (!mEffects || file == mFiles.end())
    {
        return;
    }
    const auto id = Engine::play2d(file->second, false, volume * .25f * mEffects);
    if (combat && id != Engine::INVALID_AUDIO_ID)
    {
        std::erase_if(mCues,
                      [](int handle)
                      {
                          return Engine::getState(handle) == Engine::AudioState::ERROR;
                      });
        mCues.push_back(id);
    }
#endif
}

void SoundStage::skip()
{
#if defined(MILK_PLAY_AUDIO)
    for (auto& id : mCues)
    {
        stop(id);
    }
    mCues.clear();
#endif
}

bool SoundStage::adjust(int x, int y)
{
#if defined(MILK_PLAY_AUDIO)
    const bool music = kMusic.contains(x, y);
    if (!mFiles.empty() && (music || kEffects.contains(x, y)))
    {
        auto& level = music ? mMusic : mEffects;
        level = level == 0 ? 4 : level - 1;
        auto* local = ax::UserDefault::getInstance();
        local->setIntegerForKey(music ? kMusicPref : kEffectsPref, level);
        local->flush();
        if (music && mPlaying != Engine::INVALID_AUDIO_ID)
        {
            Engine::setVolume(mPlaying, .13f * mMusic * mFade);
        }
        if (!music && !level)
        {
            skip();
        }
        play("pick", .6f);
        return true;
    }
#endif
    return false;
}

void SoundStage::controls(std::vector<viewmodel::Item>& items) const
{
    if (mFiles.empty())
    {
        return;
    }
    auto button = [&](viewmodel::Rect rect, const std::string& title, int level)
    {
        items.push_back({viewmodel::Kind::Box, rect, 0x49446d});
        items.push_back(
            {viewmodel::Kind::Text, rect, 0xfff2d0, 22, title + std::to_string(level * 25) + "%"});
    };
    button(kMusic, "音乐  ", mMusic);
    button(kEffects, "音效  ", mEffects);
}
} // namespace milk::presentation

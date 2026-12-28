#pragma once

#include "Puppet.hpp"
#include "SoundStage.hpp"
#include "milk/presentation/ClientPlan.hpp"
#include "milk/viewmodel/Game.hpp"

#include <map>
#include <vector>

namespace milk::presentation
{
/// 仅消费已经结算的表现事件。旧战场由场景持有，切换页面时先清空所有借用。
class CombatMotion
{
public:
    explicit CombatMotion(SoundStage& sound)
        : mSound(sound)
    {
    }
    void reset();
    void track(const viewmodel::Item& item, ax::Node* node);
    void start(ax::Node& layer, std::vector<viewmodel::Beat> beats, const ClientPlan& plan);
    [[nodiscard]] bool playing() const;
    /// 播完时返回 true，调用方一次性替换为最新画面。
    [[nodiscard]] bool update(float dt);

private:
    struct Actor
    {
        Puppet puppet;
        Gesture pose;
        std::vector<ax::Node*> panels;
        std::vector<std::pair<ax::Node*, ax::Vec2>> shadows;
        ax::Label* hp = nullptr;
        ax::Node* meter = nullptr;
        float fullWidth = 0;
        bool compact = false;
        bool visible = true;
    };

    struct Cue
    {
        viewmodel::Beat beat;
        float start;
        float launch;
        float hit;
        int strike;
        bool applied = false;
        bool launched = false;
    };

    struct Popup
    {
        ax::Label* label;
        ax::Vec2 origin;
        float time;
    };

    void sample(Cue& cue);
    void apply(const Cue& cue);
    void number(int actor, const std::string& text, int strike, bool guarded);
    void refreshActors();

    std::map<int, Actor> mActors;
    std::vector<Cue> mCues;
    std::vector<Popup> mNumbers;
    ax::DrawNode* mInk = nullptr;
    std::string mFont;
    SoundStage& mSound;
    float mFallTime = .75f;
    float mClock = 0;
    float mTime = 0;
    float mDuration = 0;
};
} // namespace milk::presentation

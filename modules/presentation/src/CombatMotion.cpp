#include "CombatMotion.hpp"
#include "CombatEffects.hpp"
#if defined(MILK_PLAY_AUDIO)
#include "audio/AudioEngine.h"
#endif

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace milk::presentation
{
namespace
{
using ax::Vec2;
using viewmodel::ActorPart;

float ratio(float t)
{
    return std::clamp(t, 0.f, 1.f);
}

float pulse(float time, float duration)
{
    return std::sin(std::numbers::pi_v<float> * ratio(time / duration));
}

bool restores(const viewmodel::Beat& beat)
{
    return !beat.impacts.empty() && beat.impacts.front().revived;
}
} // namespace

void CombatMotion::reset()
{
#if defined(MILK_PLAY_AUDIO)
    for (auto id : mSounds)
    {
        ax::AudioEngine::stop(id);
    }
    mSounds.clear();
#endif
    mActors.clear();
    mNumbers.clear();
    mCues.clear();
    mInk = nullptr;
    mDuration = 0;
    mTime = 0;
}

void CombatMotion::track(const viewmodel::Item& item, ax::Node* node)
{
    if (!node || item.actor < 0)
    {
        return;
    }
    auto& actor = mActors[item.actor];
    switch (item.part)
    {
        case ActorPart::Body:
            actor.compact = item.rect.h < 140;
            actor.puppet.bind(*static_cast<ax::Sprite*>(node), item.value);
            break;
        case ActorPart::Shadow:
            actor.shadows.emplace_back(node, node->getPosition());
            break;
        case ActorPart::HealthText:
            actor.hp = static_cast<ax::Label*>(node);
            actor.fullWidth = static_cast<float>(item.rect.w - 12);
            break;
        case ActorPart::HealthBar:
            actor.meter = node;
            break;
        case ActorPart::Hud:
            actor.panels.push_back(node);
            break;
        case ActorPart::Untagged:
            break;
    }
}

void CombatMotion::start(ax::Node& layer,
                         std::vector<viewmodel::Beat> beats,
                         const ClientPlan& plan)
{
    // 缺失精灵时直接使用最终投影，不能把会话卡在旧场景。
    if (std::ranges::any_of(mActors,
                            [](const auto& entry)
                            {
                                return entry.second.puppet.name().empty();
                            }))
    {
        mActors.clear();
        return;
    }
    mFont = plan.font;
    mAudio = plan.audio;
    mFallTime = plan.timing.fall;
    const auto timeline = sequence(beats, plan.timing);
    for (auto& beat : beats)
    {
        if (!mActors.contains(beat.source) ||
            std::ranges::any_of(beat.impacts,
                                [this](const auto& hit)
                                {
                                    return !mActors.contains(hit.target);
                                }))
        {
            mCues.clear();
            return;
        }
        const auto& stage = timeline[mCues.size()];
        mCues.push_back({std::move(beat), stage.start, stage.launch, stage.hit, stage.strike});
    }
    mDuration = timeline.empty() ? 0 : timeline.back().finish;
    if (playing())
    {
        mInk = ax::DrawNode::create();
        layer.addChild(mInk, 400);
    }
    refreshActors();
}

bool CombatMotion::playing() const
{
    return !mCues.empty();
}

void CombatMotion::number(int id, const std::string& text, int strike, bool guarded)
{
    const bool compact = mActors.at(id).compact;
    auto* value = ax::Label::createWithTTF(text, mFont, compact ? 23 : (guarded ? 26 : 38));
    if (!value)
    {
        return;
    }
    value->enableOutline(ax::Color4B(24, 12, 44, 255), 3);
    value->setColor(guarded ? ax::Color3B(132, 255, 240) : ax::Color3B(255, 237, 137));
    mInk->addChild(value);
    const auto where = mActors.at(id).puppet.center();
    const float side = id == 0 || id >= 3 || where.x > 1000 ? 1 : -1;
    const float offset = compact ? 47.f + strike % 2 * 18 : 87.f + strike % 2 * 40;
    mNumbers.push_back({value, where + Vec2(side * offset, compact ? 15 : 45), mTime});
}

void CombatMotion::apply(const Cue& cue)
{
    const auto& beat = cue.beat;
#if defined(MILK_PLAY_AUDIO)
    const bool fall = std::ranges::any_of(beat.impacts, &viewmodel::Impact::died);
    const auto key = fall ? "fall" : (beat.impacts.empty() ? "cast" : "strike");
    const auto sound = mAudio.find(key);
    if (sound != mAudio.end() && ax::FileUtils::getInstance()->isFileExist(sound->second))
    {
        const auto id = ax::AudioEngine::play2d(sound->second);
        if (id != ax::AudioEngine::INVALID_AUDIO_ID)
        {
            mSounds.push_back(id);
        }
    }
#endif
    for (const auto& hit : beat.impacts)
    {
        auto& target = mActors.at(hit.target);
        if (target.hp)
        {
            target.hp->setString(std::to_string(hit.hp) + " / " + std::to_string(hit.maxHp));
        }
        if (target.meter)
        {
            target.meter->setScaleX(target.fullWidth * hit.hp / hit.maxHp /
                                    target.meter->getContentSize().width);
        }
        if (hit.revived)
        {
            target.visible = true;
        }
        const bool guard = hit.shield || hit.loss == 0;
        const std::string label =
            hit.revived
                ? "+" + std::to_string(hit.hp)
                : (hit.shield ? "抵挡" : (hit.loss == 0 ? "0" : "-" + std::to_string(hit.loss)));
        number(hit.target, label, cue.strike, guard);
    }
    if (beat.impacts.empty())
    {
        if (beat.heal > 0)
        {
            number(beat.source, "+" + std::to_string(beat.heal), 0, true);
        }
        else if (beat.shields > 0)
        {
            number(beat.source, "护盾 +" + std::to_string(beat.shields), 0, true);
        }
    }
}

void CombatMotion::sample(Cue& cue)
{
    const float age = mTime - cue.start;
    const float after = mTime - cue.hit;
    if (age < 0)
    {
        return;
    }
    auto& source = mActors.at(cue.beat.source);
    if (after >= 0 && !cue.applied)
    {
        apply(cue);
        cue.applied = true;
    }
    if (cue.beat.impacts.empty() || restores(cue.beat))
    {
        if (age <= .72f)
        {
            source.pose.cast = pulse(age, .72f);
            drawCast(*mInk,
                     source.puppet.center(),
                     age / .72f,
                     restores(cue.beat) || cue.beat.heal > 0);
        }
        return;
    }
    const float launch = mTime - cue.launch;
    const float ready = cue.launch - cue.start;
    if (after < .28f)
    {
        auto& pose = source.pose;
        const float attack = ratio((launch + ready * .36f) / (ready * .36f + .04f));
        pose.windup = std::max(pose.windup, pulse(age, ready * .84f));
        pose.reach = std::max(pose.reach, attack * (1 - ratio((launch - .07f) / .35f)));
        pose.arc = std::max(pose.arc, pulse(launch + ready * .40f, ready * .40f + .41f));
    }
    const auto& body = source.puppet;
    const float reach = source.compact ? 86.f : 155.f;
    const auto from =
        body.center() + Vec2((cue.beat.source == 0 || cue.beat.source >= 3) ? reach : -141,
                             body.name() == "bat" ? -10 : (source.compact ? 15 : 31));
    for (const auto& hit : cue.beat.impacts)
    {
        auto& target = mActors.at(hit.target);
        const auto center = target.puppet.center();
        if (launch >= 0 && after < .22f)
        {
            drawTrail(*mInk,
                      body.name(),
                      from,
                      center,
                      after < 0 ? launch / (cue.hit - cue.launch) : 1 + after / .22f,
                      cue.strike);
        }
        if (after < 0)
        {
            continue;
        }
        auto& pose = target.pose;
        if (after < .42f)
        {
            const bool guard = hit.shield || hit.loss == 0;
            pose.guarded = guard;
            pose.flash = 1 - ratio(after / .23f);
            pose.recoil = std::max(pose.recoil, pulse(after + .035f, .35f) * (guard ? .37f : 1.f));
            drawImpact(*mInk, center, after / .42f, guard, cue.strike);
        }
        if (hit.died && after >= .1f && after <= mFallTime + .1f + .14f)
        {
            pose.fall = ratio((after - .1f) / mFallTime);
            drawFall(*mInk, target.puppet.foot(), pose.fall, hit.target == 0 || hit.target >= 3);
            if (pose.fall >= .95f)
            {
                target.visible = false;
            }
        }
    }
}

void CombatMotion::refreshActors()
{
    for (auto& [id, actor] : mActors)
    {
        auto& body = actor.puppet;
        if (!actor.visible)
        {
            actor.pose.fall = 1;
        }
        body.pose(mClock + id * .7f, actor.pose);
        const auto move = body.offset();
        for (auto& [shadow, base] : actor.shadows)
        {
            shadow->setPosition(base + Vec2(move.x, 0));
            shadow->setVisible(actor.visible);
        }
        if (!playing())
        {
            continue;
        }
        for (auto* panel : actor.panels)
        {
            panel->setVisible(actor.visible);
        }
        if (actor.meter)
        {
            actor.meter->setVisible(actor.visible);
        }
        if (actor.hp && (id != 0 || actor.hp->getPositionY() < 650))
        {
            actor.hp->setVisible(actor.visible);
        }
    }
}

bool CombatMotion::update(float dt)
{
    const float step = std::min(dt, .12f);
    mClock = std::fmod(mClock + step, 600.f);
    if (!playing())
    {
        refreshActors();
        return false;
    }
    mTime += step;
    if (mTime >= mDuration)
    {
        return true;
    }
    for (auto& [id, actor] : mActors)
    {
        actor.pose = {};
    }
    mInk->clear();
    for (auto& cue : mCues)
    {
        sample(cue);
    }
    for (auto& item : mNumbers)
    {
        const auto elapsed = ratio((mTime - item.time) / .51f);
        item.label->setPosition(item.origin + Vec2(0, 67 * elapsed * (2 - elapsed)));
        item.label->setScale(1 + .32f * pulse(elapsed, .44f));
        item.label->setOpacity(static_cast<std::uint8_t>(255 * ratio((1 - elapsed) * 3)));
    }
    refreshActors();
    return false;
}
} // namespace milk::presentation

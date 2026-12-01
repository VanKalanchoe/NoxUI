#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "NoxUI/Core/UITypes.h"

namespace NoxUI
{
    enum class UIEasing : uint8_t
    {
        Linear = 0,
        EaseInQuad,
        EaseOutQuad,
        EaseInOutQuad,
        EaseInCubic,
        EaseOutCubic,
        EaseInOutCubic,
        EaseOutBack,
        EaseOutExpo,
        EaseInOutBounce
    };

    inline const char* UIEasingName(UIEasing e)
    {
        switch (e)
        {
        case UIEasing::Linear:          return "Linear";
        case UIEasing::EaseInQuad:      return "EaseInQuad";
        case UIEasing::EaseOutQuad:     return "EaseOutQuad";
        case UIEasing::EaseInOutQuad:   return "EaseInOutQuad";
        case UIEasing::EaseInCubic:     return "EaseInCubic";
        case UIEasing::EaseOutCubic:    return "EaseOutCubic";
        case UIEasing::EaseInOutCubic:  return "EaseInOutCubic";
        case UIEasing::EaseOutBack:     return "EaseOutBack";
        case UIEasing::EaseOutExpo:     return "EaseOutExpo";
        case UIEasing::EaseInOutBounce: return "EaseInOutBounce";
        }
        return "EaseOutCubic";
    }

    inline float EvaluateBounceOut(float t)
    {
        constexpr float n1 = 7.5625f;
        constexpr float d1 = 2.75f;
        if (t < 1.0f / d1)
            return n1 * t * t;
        if (t < 2.0f / d1)
        {
            t -= 1.5f / d1;
            return n1 * t * t + 0.75f;
        }
        if (t < 2.5f / d1)
        {
            t -= 2.25f / d1;
            return n1 * t * t + 0.9375f;
        }
        t -= 2.625f / d1;
        return n1 * t * t + 0.984375f;
    }

    inline float EvaluateEasing(UIEasing easing, float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        switch (easing)
        {
        case UIEasing::Linear:
            return t;
        case UIEasing::EaseInQuad:
            return t * t;
        case UIEasing::EaseOutQuad:
            return 1.0f - (1.0f - t) * (1.0f - t);
        case UIEasing::EaseInOutQuad:
            return t < 0.5f ? 2.0f * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 2.0f) * 0.5f;
        case UIEasing::EaseInCubic:
            return t * t * t;
        case UIEasing::EaseOutCubic:
        {
            const float u = 1.0f - t;
            return 1.0f - u * u * u;
        }
        case UIEasing::EaseInOutCubic:
            return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f;
        case UIEasing::EaseOutBack:
        {
            constexpr float c1 = 1.70158f;
            constexpr float c3 = c1 + 1.0f;
            const float u = t - 1.0f;
            return 1.0f + c3 * u * u * u + c1 * u * u;
        }
        case UIEasing::EaseOutExpo:
            return t >= 1.0f ? 1.0f : 1.0f - std::pow(2.0f, -10.0f * t);
        case UIEasing::EaseInOutBounce:
            return t < 0.5f
                ? (1.0f - EvaluateBounceOut(1.0f - 2.0f * t)) * 0.5f
                : (1.0f + EvaluateBounceOut(2.0f * t - 1.0f)) * 0.5f;
        }
        return t;
    }

    // Paint-time 2D transform applied to an element and its subtree without re-running layout.
    struct UIRenderTransform
    {
        UIVec2 Translate{ 0.0f, 0.0f };
        UIVec2 Scale{ 1.0f, 1.0f };
        float Rotation = 0.0f;          // Clockwise rotation in degrees around Pivot
        UIVec2 Skew{ 0.0f, 0.0f };      // 2D skew angles in degrees (X, Y)
        UIVec2 Pivot{ 0.5f, 0.5f };     // Normalized 0..1 within the element's bounds

        bool IsIdentity() const
        {
            return Translate.x == 0.0f && Translate.y == 0.0f &&
                   Scale.x == 1.0f && Scale.y == 1.0f &&
                   Rotation == 0.0f && Skew.x == 0.0f && Skew.y == 0.0f;
        }
    };

    // Lightweight settled-friendly tween for animating floats, UIVec2, or UIColor in OnUpdate(dt).
    // Automatically stops at Duration so retained idle-frame skipping resumes as soon as it finishes.
    template <typename T>
    class UITween
    {
    public:
        UITween() = default;
        explicit UITween(const T& initial) : m_From(initial), m_To(initial), m_Current(initial) {}

        void Start(const T& from, const T& to, float durationSeconds, UIEasing easing = UIEasing::EaseOutCubic)
        {
            m_From = from;
            m_To = to;
            m_Duration = std::max(0.0f, durationSeconds);
            m_Elapsed = 0.0f;
            m_Easing = easing;
            if (m_Duration <= 0.0f)
            {
                m_Current = m_To;
                m_Active = false;
            }
            else
            {
                m_Current = m_From;
                m_Active = true;
            }
        }

        void StartTo(const T& to, float durationSeconds, UIEasing easing = UIEasing::EaseOutCubic)
        {
            Start(m_Current, to, durationSeconds, easing);
        }

        void Snap(const T& value)
        {
            m_From = m_To = m_Current = value;
            m_Elapsed = m_Duration;
            m_Active = false;
        }

        const T& Update(float dt)
        {
            if (!m_Active)
                return m_Current;
            m_Elapsed += std::max(0.0f, dt);
            if (m_Elapsed >= m_Duration)
            {
                m_Elapsed = m_Duration;
                m_Current = m_To;
                m_Active = false;
                return m_Current;
            }
            const float k = EvaluateEasing(m_Easing, m_Elapsed / m_Duration);
            m_Current = m_From + (m_To - m_From) * k;
            return m_Current;
        }

        const T& Value() const { return m_Current; }
        bool IsRunning() const { return m_Active; }

    private:
        T m_From{};
        T m_To{};
        T m_Current{};
        float m_Duration = 0.0f;
        float m_Elapsed = 0.0f;
        UIEasing m_Easing = UIEasing::EaseOutCubic;
        bool m_Active = false;
    };

    // Animated scalar property targeted by a UIAnimationTrack (Noesis Studio Storyboard style).
    enum class UIAnimProp : uint8_t
    {
        Opacity = 0,
        TranslateX,
        TranslateY,
        ScaleX,
        ScaleY,
        Width,
        Height,
        Rotation
    };

    inline const char* UIAnimPropName(UIAnimProp p)
    {
        switch (p)
        {
        case UIAnimProp::Opacity:    return "Opacity";
        case UIAnimProp::TranslateX: return "TranslateX";
        case UIAnimProp::TranslateY: return "TranslateY";
        case UIAnimProp::ScaleX:     return "ScaleX";
        case UIAnimProp::ScaleY:     return "ScaleY";
        case UIAnimProp::Width:      return "Width";
        case UIAnimProp::Height:     return "Height";
        case UIAnimProp::Rotation:   return "Rotation";
        }
        return "Opacity";
    }

    struct UIKeyframe
    {
        float Time = 0.0f;
        float Value = 0.0f;
        UIEasing Easing = UIEasing::EaseOutCubic;
    };

    struct UIAnimationTrack
    {
        std::string TargetName;
        UIAnimProp Property = UIAnimProp::Opacity;
        std::vector<UIKeyframe> Keyframes;

        void SetKeyframe(float time, float value, UIEasing easing = UIEasing::EaseOutCubic)
        {
            for (UIKeyframe& k : Keyframes)
            {
                if (std::abs(k.Time - time) < 0.02f)
                {
                    k.Time = time;
                    k.Value = value;
                    k.Easing = easing;
                    return;
                }
            }
            Keyframes.push_back({ std::max(0.0f, time), value, easing });
            std::sort(Keyframes.begin(), Keyframes.end(), [](const UIKeyframe& a, const UIKeyframe& b) { return a.Time < b.Time; });
        }

        float Sample(float time) const
        {
            if (Keyframes.empty()) return 0.0f;
            if (Keyframes.size() == 1 || time <= Keyframes.front().Time) return Keyframes.front().Value;
            if (time >= Keyframes.back().Time) return Keyframes.back().Value;
            for (size_t i = 0; i + 1 < Keyframes.size(); ++i)
            {
                const UIKeyframe& a = Keyframes[i];
                const UIKeyframe& b = Keyframes[i + 1];
                if (time >= a.Time && time <= b.Time)
                {
                    const float span = std::max(1e-5f, b.Time - a.Time);
                    const float k = EvaluateEasing(b.Easing, (time - a.Time) / span);
                    return a.Value + (b.Value - a.Value) * k;
                }
            }
            return Keyframes.back().Value;
        }
    };

    // Multi-track keyframe storyboard (supports live playback, looping, and timeline scrubbing).
    struct UIStoryboard
    {
        std::string Name = "DefaultStoryboard";
        float Duration = 2.0f;
        float CurrentTime = 0.0f;
        bool Playing = false;
        bool Loop = true;
        bool AutoReverse = false;
        bool Reversing = false;
        std::vector<UIAnimationTrack> Tracks;

        UIAnimationTrack& FindOrAddTrack(const std::string& targetName, UIAnimProp prop)
        {
            for (UIAnimationTrack& tr : Tracks)
                if (tr.TargetName == targetName && tr.Property == prop)
                    return tr;
            Tracks.push_back({ targetName, prop, {} });
            return Tracks.back();
        }

        void Play()  { Playing = true; }
        void Pause() { Playing = false; }
        void Stop()  { Playing = false; CurrentTime = 0.0f; Reversing = false; }

        bool Advance(float dt)
        {
            if (!Playing || Duration <= 0.0f) return false;
            if (AutoReverse)
            {
                CurrentTime += Reversing ? -dt : dt;
                if (CurrentTime >= Duration)
                {
                    CurrentTime = std::max(0.0f, 2.0f * Duration - CurrentTime);
                    Reversing = true;
                }
                else if (CurrentTime <= 0.0f)
                {
                    if (Loop)
                    {
                        CurrentTime = std::min(Duration, -CurrentTime);
                        Reversing = false;
                    }
                    else
                    {
                        CurrentTime = 0.0f;
                        Reversing = false;
                        Playing = false;
                    }
                }
            }
            else
            {
                CurrentTime += dt;
                if (CurrentTime >= Duration)
                {
                    if (Loop) CurrentTime = std::fmod(CurrentTime, Duration);
                    else { CurrentTime = Duration; Playing = false; }
                }
            }
            return true;
        }

        template <typename ApplyFn>
        void Evaluate(float timeSeconds, ApplyFn&& apply) const
        {
            for (const UIAnimationTrack& tr : Tracks)
            {
                if (!tr.Keyframes.empty())
                    apply(tr.TargetName, tr.Property, tr.Sample(timeSeconds));
            }
        }

        template <typename ApplyFn>
        void Update(float dt, ApplyFn&& apply)
        {
            if (!Advance(std::max(0.0f, dt)))
                return;
            Evaluate(CurrentTime, std::forward<ApplyFn>(apply));
        }
    };
}

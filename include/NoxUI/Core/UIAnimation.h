#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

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
        EaseOutBack
    };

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
        }
        return t;
    }

    // Paint-time 2D transform applied to an element and its subtree without re-running layout.
    struct UIRenderTransform
    {
        UIVec2 Translate{ 0.0f, 0.0f };
        UIVec2 Scale{ 1.0f, 1.0f };
        UIVec2 Pivot{ 0.5f, 0.5f }; // Normalized 0..1 within the element's bounds

        bool IsIdentity() const
        {
            return Translate.x == 0.0f && Translate.y == 0.0f && Scale.x == 1.0f && Scale.y == 1.0f;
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
}

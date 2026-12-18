#include "NoxUI/Widgets/UIRotaryKnob.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    UIRotaryKnob::UIRotaryKnob(
        std::string label,
        float value,
        float minValue,
        float maxValue,
        std::function<void(float)> onChanged)
        : Label(std::move(label))
        , MinValue(minValue)
        , MaxValue(std::max(minValue + 1e-4f, maxValue))
        , OnChanged(std::move(onChanged))
    {
        DrawBackground = false;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;
        SetValue(value, false);
    }

    void UIRotaryKnob::SetValue(float value, bool notify)
    {
        const float clamped = std::clamp(value, MinValue, MaxValue);
        if (std::abs(m_Value - clamped) < 1e-5f)
            return;
        m_Value = clamped;
        if (notify && OnChanged)
            OnChanged(m_Value);
    }

    float UIRotaryKnob::DialRadius() const
    {
        return Radius > 0.0f ? Radius : std::max(18.0f, GetResolvedStyle().FontSize * 1.55f);
    }

    std::string UIRotaryKnob::ValueText() const
    {
        if (FormatValue)
            return FormatValue(m_Value);
        char valBuf[16]{};
        std::snprintf(valBuf, sizeof(valBuf), "%.2f", m_Value);
        return valBuf;
    }

    bool UIRotaryKnob::OnPointerDown(const UIPointerEvent& e)
    {
        if (e.Button != 1 || !IsEnabled())
            return false;
        if (ResetOnCtrlClick && (e.Modifiers & UIMod::Ctrl) != 0)
        {
            SetValue(DefaultValue, true);
            if (OnCommitted)
                OnCommitted(m_Value);
            return true;
        }
        m_Dragging = true;
        m_ValueAtPress = m_Value;
        return true;
    }

    bool UIRotaryKnob::OnPointerMove(const UIPointerEvent& e)
    {
        if (!m_Dragging)
            return false;
        const float range = MaxValue - MinValue;
        const float fine = (e.Modifiers & UIMod::Shift) != 0 ? 0.1f : 1.0f;
        SetValue(m_Value - e.Delta.y * fine * (range / std::max(1.0f, DragPixels)), true);
        return true;
    }

    bool UIRotaryKnob::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == 1 && m_Dragging)
        {
            m_Dragging = false;
            if (OnCommitted && m_Value != m_ValueAtPress)
                OnCommitted(m_Value);
            return true;
        }
        return false;
    }

    UIVec2 UIRotaryKnob::ComputeDesiredSize()
    {
        const UIStyleBox& style = GetResolvedStyle();
        const float fontSize = std::max(10.0f, style.FontSize * 0.82f);
        const float radius = DialRadius();
        const float labelW = Label.empty() ? 0.0f : UILabel::MeasureText(Label, nullptr, fontSize).x;
        const float valueW = UILabel::MeasureText(ValueText(), nullptr, fontSize).x;
        const float captionW = Caption.empty() ? 0.0f : UILabel::MeasureText(Caption, nullptr, fontSize).x;
        const float w = std::max({ radius * 2.0f + 16.0f, labelW + 8.0f, valueW + 8.0f, captionW + 8.0f });
        const float h = radius * 2.0f + fontSize + (Label.empty() ? 14.0f : fontSize + 18.0f) + (Caption.empty() ? 0.0f : fontSize + 3.0f);
        return { std::max(MinSize.x, w), std::max(MinSize.y, h) };
    }

    void UIRotaryKnob::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        const UIStyleBox& style = GetResolvedStyle();
        const UIRect& b = GetBounds();
        const float fontSize = std::max(10.0f, style.FontSize * 0.82f);
        const float radius = DialRadius();
        const UIVec2 center{ b.Center().x, b.Min.y + radius + 6.0f };
        const float t = std::clamp((m_Value - MinValue) / std::max(1e-5f, MaxValue - MinValue), 0.0f, 1.0f);

        const UIColor bodyFill = theme.GetToken("Surface1", { 0.145f, 0.153f, 0.180f, 1.0f });
        const UIColor borderCol = theme.GetToken("Border", { 0.235f, 0.251f, 0.298f, 1.0f });
        const UIColor trackCol = theme.GetToken("Surface2", { 0.184f, 0.194f, 0.227f, 1.0f });
        UIColor accentCol = theme.GetToken(AccentToken.empty() ? std::string("Accent") : AccentToken, { 0.259f, 0.529f, 0.961f, 1.0f });
        if (!IsEnabled())
            accentCol.a *= 0.4f; // (a disabled dial: e.g. a pin a wire drives)
        const UIColor textCol = theme.GetToken("Text", { 0.918f, 0.929f, 0.953f, 1.0f });
        const UIColor mutedCol = theme.GetToken("TextMuted", { 0.580f, 0.616f, 0.686f, 1.0f });

        // Knob body
        drawList.AddRoundedRect(
            center - UIVec2{ radius - 4.0f, radius - 4.0f },
            center + UIVec2{ radius - 4.0f, radius - 4.0f },
            bodyFill,
            glm::vec4(radius - 4.0f),
            1.5f,
            borderCol
        );

        // Arc angles: 135 deg (bottom-left) -> 405 deg (bottom-right), 270 deg sweep
        constexpr float kStartRad = 2.3561945f;
        constexpr float kSweepRad = 4.7123890f;
        constexpr int kSteps = 20;

        auto arcPt = [&](float frac) -> UIVec2
        {
            const float a = kStartRad + frac * kSweepRad;
            return { center.x + std::cos(a) * radius, center.y + std::sin(a) * radius };
        };

        for (int i = 0; i < kSteps; ++i)
        {
            const float f0 = static_cast<float>(i) / static_cast<float>(kSteps);
            const float f1 = static_cast<float>(i + 1) / static_cast<float>(kSteps);
            const UIVec2 p0 = arcPt(f0);
            const UIVec2 p1 = arcPt(f1);
            const UIVec2 mid = (p0 + p1) * 0.5f;
            drawList.AddBezier(p0, mid, mid, p1, 3.0f, trackCol);
        }

        const int activeSteps = static_cast<int>(std::ceil(t * static_cast<float>(kSteps)));
        for (int i = 0; i < activeSteps; ++i)
        {
            const float f0 = static_cast<float>(i) / static_cast<float>(kSteps);
            const float f1 = std::min(t, static_cast<float>(i + 1) / static_cast<float>(kSteps));
            if (f1 <= f0)
                continue;
            const UIVec2 p0 = arcPt(f0);
            const UIVec2 p1 = arcPt(f1);
            const UIVec2 mid = (p0 + p1) * 0.5f;
            drawList.AddBezier(p0, mid, mid, p1, 3.2f, accentCol);
        }

        // Pointer tick on knob
        const float curAngle = kStartRad + t * kSweepRad;
        const UIVec2 tickStart = center + UIVec2{ std::cos(curAngle), std::sin(curAngle) } * (radius * 0.22f);
        const UIVec2 tickEnd = center + UIVec2{ std::cos(curAngle), std::sin(curAngle) } * (radius - 6.0f);
        drawList.AddBezier(tickStart, (tickStart + tickEnd) * 0.5f, (tickStart + tickEnd) * 0.5f, tickEnd, 2.2f, textCol);

        const Ref<UIFont> font = UIFont::GetDefault();
        // The lines under the dial: value then label (or label then value), then the caption.
        float y = center.y + radius + 3.0f;
        auto line = [&](const std::string& text, const UIColor& color)
        {
            if (text.empty())
                return;
            const UIVec2 size = UILabel::MeasureText(text, font, fontSize);
            drawList.AddText(text, font, { center.x - size.x * 0.5f, y }, fontSize, color);
            y += fontSize + 3.0f;
        };
        const bool enabled = IsEnabled();
        if (LabelAboveValue)
        {
            line(Label, mutedCol);
            line(ValueText(), enabled ? textCol : mutedCol);
        }
        else
        {
            line(ValueText(), enabled ? textCol : mutedCol);
            line(Label, mutedCol);
        }
        line(Caption, theme.GetToken("TextFaint", mutedCol));
    }

    void UIRotaryKnob::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Label, MinValue, MaxValue, m_Value, m_Dragging, Radius, ValueText(), AccentToken, LabelAboveValue, Caption, IsEnabled());
    }
}

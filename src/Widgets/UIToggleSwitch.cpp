#include "NoxUI/Widgets/UIToggleSwitch.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    UIToggleSwitch::UIToggleSwitch(
        std::string label,
        bool checked,
        std::function<void(bool)> onToggled)
        : OnToggled(std::move(onToggled))
        , m_Checked(checked)
        , m_AnimT(checked ? 1.0f : 0.0f)
    {
        StyleClass = "CheckBox";
        DrawBackground = false;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;
        Padding = UIThickness::Symmetric(2.0f, 2.0f);

        if (!label.empty())
        {
            m_Label = Ref<UILabel>(new UILabel(std::move(label)));
            m_Label->HitTestMode = UIHitTestMode::None;
            m_Label->VAlign = UIAlignment::Center;
            AddChild(m_Label);
        }
    }

    void UIToggleSwitch::SetChecked(bool checked, bool notify)
    {
        if (m_Checked == checked)
            return;
        m_Checked = checked;
        if (notify && OnToggled)
            OnToggled(m_Checked);
    }

    void UIToggleSwitch::SetLabel(const std::string& label)
    {
        if (label.empty())
        {
            if (m_Label)
            {
                RemoveChild(m_Label);
                m_Label.reset();
            }
            return;
        }
        if (!m_Label)
        {
            m_Label = Ref<UILabel>(new UILabel(label));
            m_Label->HitTestMode = UIHitTestMode::None;
            m_Label->VAlign = UIAlignment::Center;
            AddChild(m_Label);
        }
        else
        {
            m_Label->Text = label;
        }
    }

    std::string UIToggleSwitch::GetLabel() const
    {
        return m_Label ? m_Label->Text : std::string{};
    }

    bool UIToggleSwitch::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == 1 && IsEnabled() && GetBounds().Contains(e.Position))
        {
            SetChecked(!m_Checked, true);
            return true;
        }
        return false;
    }

    void UIToggleSwitch::OnUpdate(float dt)
    {
        const float target = m_Checked ? 1.0f : 0.0f;
        const float alpha = 1.0f - std::exp(-dt * 18.0f);
        m_AnimT += (target - m_AnimT) * alpha;
        if (std::abs(target - m_AnimT) < 0.002f)
            m_AnimT = target;
    }

    UIVec2 UIToggleSwitch::ComputeDesiredSize()
    {
        const UIStyleBox& style = GetResolvedStyle();
        const float trackH = std::max(16.0f, style.FontSize * 1.4f);
        const float trackW = ShowStateText ? std::max(54.0f, trackH * 2.45f) : (trackH * 1.9f);
        const float gap = style.FontSize * 0.55f;
        if (!m_Label)
            return { trackW + Padding.Horizontal(), std::max(MinSize.y, trackH + Padding.Vertical()) };

        const UIVec2 labelSize = m_Label->Measure();
        return {
            trackW + gap + labelSize.x + Padding.Horizontal(),
            std::max({ MinSize.y, trackH + Padding.Vertical(), labelSize.y + Padding.Vertical() })
        };
    }

    void UIToggleSwitch::ArrangeChildren(const UIRect& contentRect)
    {
        if (!m_Label)
            return;
        m_Label->FontName = GetFontName();
        if (InlineStyle.TextColor)
        {
            m_Label->UseColorOverride = true;
            m_Label->ColorOverride = *InlineStyle.TextColor;
        }
        if (InlineStyle.FontSize)
            m_Label->FontSizeOverride = *InlineStyle.FontSize;
        const UIStyleBox& style = GetResolvedStyle();
        const float trackH = std::max(16.0f, style.FontSize * 1.4f);
        const float trackW = ShowStateText ? std::max(54.0f, trackH * 2.45f) : (trackH * 1.9f);
        const float gap = style.FontSize * 0.55f;
        UIRect textRect = contentRect;
        textRect.Min.x = std::min(textRect.Max.x, textRect.Min.x + trackW + gap);
        m_Label->Arrange(textRect);
    }

    void UIToggleSwitch::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);

        const UIStyleBox& style = GetResolvedStyle();
        const UIRect& b = GetBounds();
        const float trackH = std::max(16.0f, style.FontSize * 1.4f);
        const float trackW = ShowStateText ? std::max(54.0f, trackH * 2.45f) : (trackH * 1.9f);
        const UIVec2 tMin{ b.Min.x + Padding.Left, b.Min.y + (b.Height() - trackH) * 0.5f };
        const UIVec2 tMax{ tMin.x + trackW, tMin.y + trackH };

        const UIColor offBg = UseCustomOffColor ? OffColor : theme.GetToken("Track", theme.GetToken("Surface2", { 0.184f, 0.194f, 0.227f, 1.0f }));
        const UIColor onBg = UseCustomOnColor ? OnColor : theme.GetToken("Accent", OnColor);
        const UIColor trackBg{
            offBg.r + (onBg.r - offBg.r) * m_AnimT,
            offBg.g + (onBg.g - offBg.g) * m_AnimT,
            offBg.b + (onBg.b - offBg.b) * m_AnimT,
            1.0f
        };

        const bool hovered = HasState(GetState(), UIState::Hovered);
        const UIColor borderColor = hovered
            ? (UseCustomOnColor ? onBg : theme.GetToken("AccentHover", onBg))
            : style.BorderColor;

        const float tr = (TrackRadius >= 0.0f) ? std::min(TrackRadius, trackH * 0.5f) : (trackH * 0.5f);
        drawList.AddRoundedRect(tMin, tMax, trackBg, glm::vec4(tr), std::max(1.0f, style.BorderThickness), borderColor);

        const float inset = 3.0f;
        const float knobH = (TrackRadius >= 0.0f) ? std::max(8.0f, trackH - inset * 2.0f) : (trackH * 0.75f);
        const float knobW = knobH;
        const float knobR = (TrackRadius >= 0.0f) ? std::max(1.0f, tr - 1.0f) : (knobH * 0.5f);
        const float travelMin = tMin.x + (TrackRadius >= 0.0f ? inset : (trackH * 0.5f - knobW * 0.5f));
        const float travelMax = tMax.x - (TrackRadius >= 0.0f ? (inset + knobW) : (trackH * 0.5f + knobW * 0.5f));

        if (ShowStateText)
        {
            const float stFs = std::max(10.0f, trackH * 0.50f);
            const char* stTxt = m_Checked ? "ON" : "OFF";
            const Ref<UIFont> font = !GetFontName().empty() ? UIFont::GetFont(GetFontName()) : Ref<UIFont>{};
            const UIVec2 ts = UILabel::MeasureText(stTxt, font, stFs);
            const float openLeft = tMin.x + 2.0f;
            const float openRight = tMax.x - 2.0f;
            const float tx = m_Checked
                ? (openLeft + (std::max(openLeft, travelMax) - openLeft - ts.x) * 0.5f)
                : ((travelMin + knobW) + (openRight - (travelMin + knobW) - ts.x) * 0.5f);
            const float ty = tMin.y + (trackH - ts.y) * 0.5f;
            const UIColor txtCol = m_Checked ? (UseCustomOnColor ? UIColor{ 1.0f, 1.0f, 1.0f, 0.96f } : theme.GetToken("OnAccent", { 1.0f, 1.0f, 1.0f, 0.96f }))
                                             : UIColor{ 0.62f, 0.66f, 0.72f, 0.92f };
            drawList.AddText(stTxt, font, { tx, ty }, stFs, txtCol);
        }
        const float kx = travelMin + m_AnimT * std::max(0.0f, travelMax - travelMin);
        const float ky = tMin.y + (trackH - knobH) * 0.5f;
        // The knob turns OnAccent as the track turns Accent (a dark knob on a light track; white on a coloured one).
        const UIColor offKnob = theme.GetToken("Text", { 0.95f, 0.97f, 1.0f, 1.0f });
        const UIColor onKnob = UseCustomOnColor ? offKnob : theme.GetToken("OnAccent", offKnob);
        const UIColor knobCol = UseCustomKnobColor ? KnobColor : glm::mix(offKnob, onKnob, m_AnimT);
        drawList.AddRoundedRect({ kx, ky }, { kx + knobW, ky + knobH }, knobCol, glm::vec4(knobR));
    }

    void UIToggleSwitch::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(UseCustomOnColor, OnColor, UseCustomOffColor, OffColor, UseCustomKnobColor, KnobColor, TrackRadius, ShowStateText, m_Checked, m_AnimT, m_Label);
    }
}

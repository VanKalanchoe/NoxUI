#include "NoxUI/Widgets/UIBadge.h"

#include <algorithm>

#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    UIBadge::UIBadge(std::string text, const UIColor& badgeColor)
        : BadgeColor(badgeColor)
    {
        StyleClass = "Label";
        DrawBackground = false;
        HitTestMode = UIHitTestMode::None;
        Padding = UIThickness::Symmetric(8.0f, 3.0f);

        m_Label = Ref<UILabel>(new UILabel(std::move(text)));
        m_Label->HitTestMode = UIHitTestMode::None;
        m_Label->HAlign = UIAlignment::Center;
        m_Label->VAlign = UIAlignment::Center;
        AddChild(m_Label);
    }

    void UIBadge::SetText(const std::string& text)
    {
        if (m_Label)
            m_Label->Text = text;
    }

    const std::string& UIBadge::GetText() const
    {
        static const std::string kEmpty;
        return m_Label ? m_Label->Text : kEmpty;
    }

    UIVec2 UIBadge::ComputeDesiredSize()
    {
        const UIStyleBox& style = GetResolvedStyle();
        if (m_Label && IsStyled())
        {
            m_Label->FontName = GetFontName();
            m_Label->FontSizeOverride = InlineStyle.FontSize ? *InlineStyle.FontSize : style.FontSize;
            m_Label->UseColorOverride = true;
            m_Label->ColorOverride = style.TextColor;
        }
        else if (m_Label)
        {
            m_Label->FontName = GetFontName();
            if (InlineStyle.FontSize)
                m_Label->FontSizeOverride = *InlineStyle.FontSize;
            else if (m_Label->FontSizeOverride <= 0.0f)
                m_Label->FontSizeOverride = std::max(13.0f, style.FontSize * 0.85f);
        }
        const UIVec2 labelSize = m_Label ? m_Label->Measure() : UIVec2{ style.FontSize * 1.4f, style.FontSize };
        return {
            std::max(MinSize.x, labelSize.x + Padding.Horizontal()),
            std::max(MinSize.y, labelSize.y + Padding.Vertical())
        };
    }

    void UIBadge::ArrangeChildren(const UIRect& contentRect)
    {
        if (m_Label)
        {
            m_Label->FontName = GetFontName();
            if (InlineStyle.TextColor)
            {
                m_Label->UseColorOverride = true;
                m_Label->ColorOverride = *InlineStyle.TextColor;
            }
            m_Label->Arrange(contentRect);
        }
    }

    bool UIBadge::IsStyled() const
    {
        return StyleClass != "Label";
    }

    void UIBadge::ApplyStyleLayout(const UIStyleBox& style)
    {
        if (!IsStyled())
            return;
        Padding = style.Padding;
        DrawBackground = true;
    }

    void UIBadge::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        if (IsStyled())
        {
            UIElement::OnPaint(drawList, theme); // (the style's fill, border and corners)
            return;
        }
        const UIRect& b = GetBounds();
        const float r = b.Height() * 0.5f;
        drawList.AddRoundedRect(
            b.Min,
            b.Max,
            { BadgeColor.r, BadgeColor.g, BadgeColor.b, 0.24f },
            glm::vec4(r),
            1.0f,
            { BadgeColor.r, BadgeColor.g, BadgeColor.b, 0.85f }
        );
    }

    void UIBadge::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(BadgeColor, m_Label);
    }
}

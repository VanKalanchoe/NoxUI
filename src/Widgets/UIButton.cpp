#include "NoxUI/Widgets/UIButton.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UISvgIcons.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    namespace
    {
        UIStyleBox ResolveButtonStyle(const UIButton& button, const UIStyleBox& fallback)
        {
            if (const UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetTheme())
                return ctx->GetTheme()->Resolve(
                    button.StyleClass,
                    button.EffectiveStyleVariant(),
                    button.StyleClasses,
                    button.GetState(),
                    button.InlineStyle.Empty() ? nullptr : &button.InlineStyle);
            return fallback;
        }
    }

    UIButton::UIButton(std::string text, std::function<void()> onClick)
        : OnClick(std::move(onClick))
    {
        StyleClass = "Button";
        DrawBackground = true;
        ClipChildren = true;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;

        m_Label = Ref<UILabel>(new UILabel(std::move(text)));
        m_Label->HAlign = UIAlignment::Center;
        m_Label->VAlign = UIAlignment::Center;
        AddChild(m_Label);
    }

    UIButton::~UIButton() = default;

    namespace
    {
        UIButton::IconResolver& DefaultIconResolverStorage()
        {
            static UIButton::IconResolver resolver;
            return resolver;
        }
    }

    void UIButton::SetDefaultIconResolver(IconResolver resolver)
    {
        DefaultIconResolverStorage() = std::move(resolver);
    }

    const UIButton::IconResolver& UIButton::GetDefaultIconResolver()
    {
        return DefaultIconResolverStorage();
    }

    std::string UIButton::ResolvedIcon() const
    {
        if (!Icon.empty())
            return Icon;
        if (!AutoIcon || m_Label->Text.empty() || (StyleClass != "Button" && !IconReplacesText))
            return {};
        const IconResolver& resolver = DefaultIconResolverStorage();
        return resolver ? resolver(m_Label->Text) : std::string{};
    }

    bool UIButton::ShowsText(const std::string& icon) const
    {
        return !m_Label->Text.empty() && !(IconReplacesText && !icon.empty());
    }

    float UIButton::IconPixels(float fontSize) const
    {
        if (IconSize > 0.0f)
            return IconSize;
        return std::round(std::max(12.0f, fontSize) * 1.0625f); // 17 px next to 16 px text
    }

    float UIButton::IconGap(float fontSize)
    {
        return std::round(std::max(12.0f, fontSize) * 0.5f); // 8 px next to 16 px text
    }

    float UIButton::ChevronPixels(float fontSize)
    {
        return std::round(std::max(12.0f, fontSize) * 0.75f); // 12 px next to 16 px text
    }

    float UIButton::ChevronRoom(float fontSize) const
    {
        return Chevron ? ChevronPixels(fontSize) + std::round(std::max(12.0f, fontSize) * 0.375f) : 0.0f; // 12 + 6 px next to 16 px text
    }

    float UIButton::BadgeRoom(const UIStyleBox& style) const
    {
        if (Badge.empty())
            return 0.0f;
        const std::string& fontName = !FontName.empty() ? FontName : style.Font;
        const Ref<UIFont> font = !fontName.empty() ? UIFont::GetFont(fontName) : m_Label->FontAsset;
        return std::round(std::max(12.0f, style.FontSize) * 0.375f) + UILabel::MeasureText(Badge, font, style.FontSize).x; // 6 px gap next to 16 px text
    }

    void UIButton::SetText(const std::string& text)
    {
        m_Label->Text = text;
    }

    const std::string& UIButton::GetText() const
    {
        return m_Label->Text;
    }

    bool UIButton::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == 1 && IsEnabled() && GetBounds().Contains(e.Position))
        {
            if (!VisualStateGroups.empty())
                GoToVisualState(*this, "MouseOver");
            FireTriggers(UITriggerEvent::Click);
            if (OnClick)
                OnClick();
            return true;
        }
        return UIElement::OnPointerUp(e);
    }

    namespace
    {
        // The space between the button's edge and its text: the button's own Padding where it sets one (a compact button),
        // else its style's. Never both -- measured and arranged with the same one.
        UIThickness ButtonPadding(const UIButton& button, const UIStyleBox& style)
        {
            const UIThickness& own = button.Padding;
            const bool hasOwn = own.Left != 0.0f || own.Top != 0.0f || own.Right != 0.0f || own.Bottom != 0.0f;
            return hasOwn ? own : style.Padding;
        }
    }

    UIVec2 UIButton::ComputeDesiredSize()
    {
        const UIStyleBox style = ResolveButtonStyle(*this, GetResolvedStyle());
        const UIThickness padding = ButtonPadding(*this, style);
        m_Label->FontName = !FontName.empty() ? FontName : style.Font;
        m_Label->FontSizeOverride = style.FontSize;
        const std::string icon = ResolvedIcon();
        const UIVec2 labelSize = m_Label->Measure();
        UIVec2 content = labelSize;
        if (!icon.empty())
        {
            const float iconPx = IconPixels(style.FontSize);
            const bool hasText = ShowsText(icon);
            content.x = hasText ? labelSize.x + iconPx + IconGap(style.FontSize) : iconPx;
            content.y = std::max(hasText ? labelSize.y : 0.0f, iconPx);
        }
        UIVec2 desired{ content.x + BadgeRoom(style) + ChevronRoom(style.FontSize) + padding.Horizontal(), content.y + padding.Vertical() };
        // Elements a document put into the button (a picture, several labels) lie over its whole area: it is at least as large as they are.
        for (const auto& child : GetChildren())
            if (child != m_Label)
                desired = glm::max(desired, child->Measure() + UIVec2(Padding.Horizontal(), Padding.Vertical()));
        return desired;
    }

    float UIButton::MinimumWidth()
    {
        if (TextElide == UITextElide::Middle)
            return UIElement::MinimumWidth();
        // The icon and the label whole, and at most min_pad (style metric, default 6) of the padding each side: the padding gives
        // way first (a segmented control's segments narrow until their labels touch that margin).
        const UIStyleBox style = ResolveButtonStyle(*this, GetResolvedStyle());
        const UIThickness padding = ButtonPadding(*this, style);
        const std::string icon = ResolvedIcon();
        const float labelW = m_Label->Measure().x;
        float content = labelW;
        if (!icon.empty())
        {
            const float iconPx = IconPixels(style.FontSize);
            content = ShowsText(icon) ? labelW + iconPx + IconGap(style.FontSize) : iconPx;
        }
        const float minPad = style.Metric("min_pad", 6.0f);
        content += BadgeRoom(style) + ChevronRoom(style.FontSize);
        return std::max(LayoutMinSize().x, content + std::min(padding.Left, minPad) + std::min(padding.Right, minPad));
    }

    void UIButton::ArrangeChildren(const UIRect& contentRect)
    {
        const UIStyleBox style = ResolveButtonStyle(*this, GetResolvedStyle());
        m_Label->FontName = !FontName.empty() ? FontName : style.Font;
        m_Label->UseColorOverride = true;
        m_Label->ColorOverride = style.TextColor;
        m_Label->FontSizeOverride = style.FontSize;
        const bool startAligned = AlignStart || StyleClass == "MenuItem" || StyleClass == "TreeRow" || StyleClass == "SectionHeader";
        m_Label->HAlign = startAligned ? UIAlignment::Start : UIAlignment::Center;
        m_Label->Elide = TextElide;
        m_IconColor = IconColor.a > 0.0f ? IconColor : style.TextColor;

        // The chevron of a menu button at the right end, inside the padding; the icon and text take the rest.
        const float chevronRoom = ChevronRoom(style.FontSize);
        const float badgeRoom = BadgeRoom(style);
        UIRect bounds = GetBounds();
        if (chevronRoom + badgeRoom > 0.0f)
        {
            // A menu button wider than it needs (a theme's least width): the text, its badge and its chevron stay together, centred as one
            // (or at the left for start-aligned rows), not the text centred and the chevron far off at the right end.
            const float extra = bounds.Width() - m_ReserveRight - ComputeDesiredSize().x;
            if (extra > 0.0f)
            {
                if (!startAligned)
                    bounds.Min.x += extra * 0.5f;
                bounds.Max.x -= startAligned ? extra : extra * 0.5f;
            }
        }
        bounds.Max.x = std::max(bounds.Min.x, bounds.Max.x - m_ReserveRight - chevronRoom - badgeRoom);
        UIRect inner = bounds.Inset(ButtonPadding(*this, style));
        m_BadgeRect = {};
        m_BadgeFontSize = style.FontSize;
        if (badgeRoom > 0.0f && inner.Max.x + badgeRoom <= GetBounds().Max.x)
        {
            // Right after the label's room, as high as the text, vertically centred like it.
            const float gap = std::round(std::max(12.0f, style.FontSize) * 0.375f);
            const float midY = (bounds.Min.y + bounds.Max.y) * 0.5f;
            const float lineH = style.FontSize * 1.25f;
            m_BadgeRect = { { inner.Max.x + gap, midY - lineH * 0.5f }, { inner.Max.x + badgeRoom, midY + lineH * 0.5f } };
        }
        m_ChevronRect = {};
        if (chevronRoom > 0.0f)
        {
            const float px = ChevronPixels(style.FontSize);
            const float right = inner.Max.x + badgeRoom + chevronRoom;
            const float midY = (bounds.Min.y + bounds.Max.y) * 0.5f;
            if (right - px >= GetBounds().Min.x)
                m_ChevronRect = { { right - px, midY - px * 0.5f }, { right, midY + px * 0.5f } };
        }

        std::string icon = ResolvedIcon();
        const bool showText = ShowsText(icon);
        const Ref<UIFont> btnFont = !m_Label->FontName.empty() ? UIFont::GetFont(m_Label->FontName) : m_Label->FontAsset;
        const float textWidth = showText ? UILabel::MeasureText(m_Label->Text, btnFont, style.FontSize).x : 0.0f;

        // The icon left of the text: the pair is centred as one (or starts at the left edge for rows). A button too narrow for
        // the icon and a few letters drops the icon first; an icon-only button centres it and lets the padding give way.
        m_DrawnIcon.clear();
        if (!icon.empty())
        {
            const float iconPx = IconPixels(style.FontSize);
            const float gap = IconGap(style.FontSize);
            const float midY = (bounds.Min.y + bounds.Max.y) * 0.5f;
            if (!showText)
            {
                // The icon alone, centred; a symbol button smaller than the icon shrinks it to fit.
                const float fit = std::min({ iconPx, bounds.Width(), bounds.Height() });
                if (fit >= 8.0f)
                {
                    const float left = startAligned ? inner.Min.x : (bounds.Min.x + bounds.Max.x - fit) * 0.5f;
                    m_IconRect = { { left, midY - fit * 0.5f }, { left + fit, midY + fit * 0.5f } };
                    m_DrawnIcon = std::move(icon);
                }
            }
            else if (inner.Width() + 0.5f >= iconPx + gap + std::min(textWidth, style.FontSize * 2.0f)) // (+0.5: measured to fit exactly)
            {
                const float textRoom = std::min(textWidth, inner.Width() - iconPx - gap);
                const float total = iconPx + gap + textRoom;
                const float left = startAligned ? inner.Min.x : std::max(inner.Min.x, (inner.Min.x + inner.Max.x - total) * 0.5f);
                m_IconRect = { { left, midY - iconPx * 0.5f }, { left + iconPx, midY + iconPx * 0.5f } };
                m_DrawnIcon = std::move(icon);
                inner.Min.x = left + iconPx + gap;
                inner.Max.x = std::max(inner.Min.x, std::min(inner.Max.x, inner.Min.x + textRoom + 0.5f));
                m_Label->HAlign = UIAlignment::Start;
            }
        }

        // A button smaller than its text and padding, where the text would fit without the padding (a fixed 24 px "x"): the
        // padding gives way before the text is cut. A text too long even for that keeps the padding and is shortened.
        const float widest = std::max(0.0f, bounds.Width() - 2.0f);
        if (m_DrawnIcon.empty() && textWidth > inner.Width() && textWidth <= widest)
        {
            const float width = textWidth;
            const float left = std::clamp((inner.Min.x + inner.Max.x - width) * 0.5f, bounds.Min.x + 1.0f, std::max(bounds.Min.x + 1.0f, bounds.Max.x - 1.0f - width));
            inner.Min.x = left;
            inner.Max.x = left + width;
        }
        // A symbol button whose icon is drawn hides its text (the text stays when there is no room for the icon).
        m_Label->Visible = showText || m_DrawnIcon.empty();
        m_Label->Arrange(inner);

        // A shortened text is readable in full by resting the pointer on the button.
        const bool cut = showText && TextElide != UITextElide::None && inner.Width() > 1.0f && textWidth > inner.Width() + 0.5f;
        if (cut && (Tooltip.empty() || m_AutoTooltip))
        {
            Tooltip = m_Label->Text;
            m_AutoTooltip = true;
        }
        else if (!cut && m_AutoTooltip)
        {
            Tooltip.clear();
            m_AutoTooltip = false;
        }

        // The elements a document put into the button, each by its own alignment and margin. The button's own label was placed above.
        if (GetChildren().size() > 1)
        {
            const UIRect own = m_Label->GetBounds();
            UIElement::ArrangeChildren(contentRect);
            m_Label->Arrange(own);
        }
    }

    void UIButton::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
        if (!m_DrawnIcon.empty())
            UISvgIcons::Get().Draw(drawList, m_DrawnIcon, m_IconRect.Min, m_IconRect.Max, m_IconColor, IconStrokeWidth);
        if (m_ChevronRect.Width() > 0.0f)
            UISvgIcons::Get().Draw(drawList, "lucide:chevron-down", m_ChevronRect.Min, m_ChevronRect.Max, m_IconColor, IconStrokeWidth);
        if (m_BadgeRect.Width() > 0.0f)
        {
            const Ref<UIFont> font = !m_Label->FontName.empty() ? UIFont::GetFont(m_Label->FontName) : m_Label->FontAsset;
            const UIVec2 size = UILabel::MeasureText(Badge, font, m_BadgeFontSize);
            const UIVec2 pos{ m_BadgeRect.Min.x, (m_BadgeRect.Min.y + m_BadgeRect.Max.y - size.y) * 0.5f };
            drawList.AddText(Badge, font, pos, m_BadgeFontSize, theme.GetToken("TextMuted", m_Label->ColorOverride));
        }
    }

    void UIButton::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(TextElide, m_Label, m_AutoTooltip, Icon, IconSize, IconStrokeWidth, AutoIcon, IconReplacesText, IconColor, AlignStart, Chevron, Badge, m_BadgeRect.Min, m_BadgeRect.Max, m_BadgeFontSize, m_ChevronRect.Min, m_ChevronRect.Max, m_ReserveRight, m_DrawnIcon, m_IconRect.Min, m_IconRect.Max,
          m_IconColor);
    }
}

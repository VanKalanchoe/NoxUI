#include "NoxUI/Widgets/UIThumbnail.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Core/UITheme.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UISvgIcons.h"

namespace NoxUI
{
    namespace
    {
        constexpr uint64_t kDoubleClickMs = 350;
    }

    UIThumbnail::UIThumbnail()
    {
        StyleClass = "Thumbnail";
        DrawBackground = true;
        HitTestMode = UIHitTestMode::Self;
        WidthMode = UISizeMode::Auto;
        HeightMode = UISizeMode::Auto;
    }

    bool UIThumbnail::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button != 1 || !IsEnabled() || !GetBounds().Contains(e.Position))
            return false;
        const uint64_t now = GetTimeMs();
        const bool quick = m_LastClickMs != 0 && now - m_LastClickMs < kDoubleClickMs;
        m_LastClickMs = quick ? 0 : now;
        // (copies: the callback may rebuild the panel this thumbnail is in)
        if (quick && OnActivate)
        {
            auto activate = OnActivate;
            activate();
        }
        else if (!quick && OnClick)
        {
            auto click = OnClick;
            click();
        }
        return true;
    }

    UIVec2 UIThumbnail::ComputeDesiredSize()
    {
        // The theme's width / height decide (a square); 64 without them.
        return { 64.0f, 64.0f };
    }

    void UIThumbnail::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
        const UIStyleBox& style = GetStyle();
        const UIRect& b = GetBounds();
        const float side = std::min(b.Width(), b.Height());
        if (side <= 0.0f)
            return;
        const glm::vec2 min{ std::round(b.Center().x - side * 0.5f), std::round(b.Center().y - side * 0.5f) };
        const glm::vec2 max = min + glm::vec2(side);
        const glm::vec4 radius = style.CornerRadius.ToVec4();
        if (Picture != kInvalidTextureID)
            drawList.AddTexturedQuad(min, max, Picture, PictureUV0, PictureUV1, glm::vec4(1.0f), radius);
        else if (Swatch.a > 0.0f)
            drawList.AddRoundedRect(min, max, { Swatch.r, Swatch.g, Swatch.b, 1.0f }, radius);
        else if (!Icon.empty())
        {
            const float inset = std::round(side * 0.3f);
            const UIColor color = Empty ? theme.GetToken("TextFaint", style.TextColor) : theme.GetToken("TextMuted", style.TextColor);
            UISvgIcons::Get().Draw(drawList, Icon, min + glm::vec2(inset), max - glm::vec2(inset), color);
        }
    }

    void UIThumbnail::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Picture, PictureUV0, PictureUV1, Swatch, Icon, Empty);
    }
}

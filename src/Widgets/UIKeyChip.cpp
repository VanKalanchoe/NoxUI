#include "NoxUI/Widgets/UIKeyChip.h"

#include <algorithm>

#include "NoxUI/Core/UITheme.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIIcons.h"
#include "NoxUI/Rendering/UISvgIcons.h"

namespace NoxUI
{
    UIKeyChip::UIKeyChip(std::string text, std::function<void()> onRemove)
        : UIButton(std::move(text), {})
        , OnRemove(std::move(onRemove))
    {
        StyleClass = "KeyChip";
        AutoIcon = false; // a key's name, not an action
        TextElide = UITextElide::None;
    }

    UIRect UIKeyChip::GetRemoveRect() const
    {
        if (!OnRemove)
            return {};
        const UIRect& b = GetBounds();
        const float right = b.Max.x - std::max(6.0f, Padding.Right > 0.0f ? Padding.Right * 0.6f : 6.0f);
        const float midY = (b.Min.y + b.Max.y) * 0.5f;
        return { { right - kRemoveSize, midY - kRemoveSize * 0.5f }, { right, midY + kRemoveSize * 0.5f } };
    }

    UIVec2 UIKeyChip::ComputeDesiredSize()
    {
        UIVec2 size = UIButton::ComputeDesiredSize();
        if (OnRemove)
            size.x += kRemoveSize + kRemoveGap;
        return size;
    }

    void UIKeyChip::ArrangeChildren(const UIRect& contentRect)
    {
        // The text and icon take the chip less the remove mark at its right end.
        m_ReserveRight = OnRemove ? kRemoveSize + kRemoveGap : 0.0f;
        UIButton::ArrangeChildren(contentRect);
    }

    bool UIKeyChip::OnPointerMove(const UIPointerEvent& e)
    {
        const bool over = OnRemove && GetRemoveRect().Inset(UIThickness::All(-3.0f)).Contains(e.Position);
        if (over != m_OverRemove)
        {
            m_OverRemove = over;
            Tooltip = over ? RemoveTooltip : std::string();
        }
        return UIButton::OnPointerMove(e);
    }

    bool UIKeyChip::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == 1 && IsEnabled() && OnRemove && GetRemoveRect().Inset(UIThickness::All(-3.0f)).Contains(e.Position))
        {
            auto remove = OnRemove; // (removing may destroy this chip)
            remove();
            return true;
        }
        return UIButton::OnPointerUp(e);
    }

    void UIKeyChip::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIButton::OnPaint(drawList, theme);
        if (!OnRemove)
            return;
        const bool hovered = HasState(GetState(), UIState::Hovered);
        if (!hovered && !m_OverRemove)
            return;
        const UIRect r = GetRemoveRect();
        const UIColor color = theme.GetToken(m_OverRemove ? "Text" : "TextMuted", { 0.9f, 0.9f, 0.9f, 1.0f });
        if (!RemoveIcon.empty() && UISvgIcons::Get().Draw(drawList, RemoveIcon, r.Min, r.Max, color))
            return;
        const float inset = 3.0f;
        Icons::DrawSegment(drawList, { r.Min.x + inset, r.Min.y + inset }, { r.Max.x - inset, r.Max.y - inset }, 1.6f, color);
        Icons::DrawSegment(drawList, { r.Max.x - inset, r.Min.y + inset }, { r.Min.x + inset, r.Max.y - inset }, 1.6f, color);
    }

    void UIKeyChip::HashState(UIStateHasher& h) const
    {
        UIButton::HashState(h);
        h(static_cast<bool>(OnRemove), RemoveIcon, RemoveTooltip, m_OverRemove);
    }
}

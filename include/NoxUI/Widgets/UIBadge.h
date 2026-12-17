#pragma once

#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    class UILabel;

    // Compact pill-shaped status/tag badge: a tint of BadgeColor with its edge. Given a StyleClass of its own (not "Label", e.g. the
    // theme's "Pill"), the style draws it instead: its fill, border, corner radius, padding, text colour, font size and font (a
    // solid chip such as the Project Manager's "Sample").
    class UIBadge : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIBadge)
        explicit UIBadge(
            std::string text,
            const UIColor& badgeColor = { 0.24f, 0.56f, 0.96f, 1.0f });

        void SetText(const std::string& text);
        const std::string& GetText() const;
        UIColor BadgeColor{ 0.24f, 0.56f, 0.96f, 1.0f };

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;
        void ApplyStyleLayout(const UIStyleBox& style) override;

    private:
        bool IsStyled() const;
        Ref<UILabel> m_Label;
    };
}

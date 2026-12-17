#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{

    class UIButton : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIButton)
        explicit UIButton(std::string text = {}, std::function<void()> onClick = {});
        ~UIButton() override;

        void SetText(const std::string& text);
        const std::string& GetText() const;

        std::function<void()> OnClick;
        // How a text wider than the button is shortened (Middle for file and asset names). While it is shortened and the
        // button has no tooltip of its own, the full text is its tooltip.
        UITextElide TextElide = UITextElide::End;

        // An SVG icon left of the text ("<set>:<icon>" of UISvgIcons, e.g. "lucide:save"), drawn in the text's colour. Without
        // a text the button shows the icon alone. Empty: the default icon resolver's choice for the text (AutoIcon), else none.
        std::string Icon;
        // The icon's size in pixels; 0 = a little larger than the text (17 px next to 16 px text).
        float IconSize = 0.0f;
        // The icon's line width in the 24-unit icon grid (Lucide draws with 2).
        float IconStrokeWidth = 2.0f;
        // Ask the default icon resolver for an icon when Icon is empty (only buttons of the "Button" style class). Off for
        // buttons that show a value rather than an action (an asset picker shows the asset's name).
        bool AutoIcon = true;
        // A symbol button ("X", "<", "+"): when Icon or the resolver gives an icon (any style class), the icon is drawn alone
        // and the text is only the fallback for a program without icons.
        bool IconReplacesText = false;
        // The icon's colour; alpha 0 (the default) draws it in the text's colour.
        UIColor IconColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        // Icon and text start at the left edge (a row in a list) instead of being centred. Always so for the MenuItem, TreeRow
        // and SectionHeader style classes.
        bool AlignStart = false;
        // A menu button (a viewport's "Perspective", "Show"): a small chevron at the right end, after the icon and text, says that
        // a click opens a menu. Drawn in the text's colour, sized from the font (ChevronPixels).
        bool Chevron = false;
        const UIRect& GetChevronRect() const { return m_ChevronRect; } // (where the chevron is drawn; empty without one)
        // A short text after the label in the theme's TextMuted (a tab's count: "Scene Hierarchy 12"). Measured with the button,
        // so a badge never overlaps the label; empty for none.
        std::string Badge;

        // The application's label -> icon table: returns "<set>:<icon>" for a button text, or empty for none. One for the
        // whole program (an editor sets it once at start-up).
        using IconResolver = std::function<std::string(std::string_view text)>;
        static void SetDefaultIconResolver(IconResolver resolver);
        static const IconResolver& GetDefaultIconResolver();

        // The icon this button draws (Icon, else the resolver's choice), empty for none.
        std::string ResolvedIcon() const;

        bool OnPointerUp(const UIPointerEvent& e) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;
        // An action's label shows whole ("Edit", "Play"): its icon and text with up to min_pad (style metric, 6) of padding each
        // side. A button that shows a name (TextElide Middle: a file, an asset) gives way like a field: its minimum sizes.
        float MinimumWidth() override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;

        // Room at the right end that the icon and text leave free (a key chip's remove mark).
        float m_ReserveRight = 0.0f;

    private:
        float IconPixels(float fontSize) const;
        // The text shown next to the icon: none for a symbol button whose icon replaces it.
        bool ShowsText(const std::string& icon) const;
        static float IconGap(float fontSize);
        // The chevron's size and the room it takes at the right end (chevron + the gap before it); 0 without Chevron.
        static float ChevronPixels(float fontSize);
        float ChevronRoom(float fontSize) const;
        // The room the badge takes after the label (the gap before it + its text); 0 without a badge.
        float BadgeRoom(const UIStyleBox& style) const;

        Ref<UILabel> m_Label;
        bool m_AutoTooltip = false;
        std::string m_DrawnIcon;     // the icon arranged this pass (empty: none, or no room for it)
        UIRect m_IconRect{};
        UIColor m_IconColor{ 1.0f };
        UIRect m_ChevronRect{};      // where the chevron is drawn (empty: none)
        UIRect m_BadgeRect{};        // where the badge is drawn (empty: none, or no room for it)
        float m_BadgeFontSize = 0.0f;
    };
}

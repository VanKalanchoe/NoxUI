#pragma once

#include <functional>
#include <string>

#include "NoxUI/Widgets/UIButton.h"

namespace NoxUI
{
    // One key, mouse button or gamepad input bound to something, as a small rounded chip ("W", "Space", "Left Stick"). A UIButton
    // of the "KeyChip" style class: Icon shows the kind of input (a keyboard key, a mouse, a gamepad), OnClick picks the chip.
    // With OnRemove set, an "x" at the chip's right end removes the binding (it shows while the pointer is over the chip).
    class UIKeyChip : public UIButton
    {
    public:
        NOXUI_STATE_HASH(UIKeyChip)
        explicit UIKeyChip(std::string text = {}, std::function<void()> onRemove = {});

        std::function<void()> OnRemove;
        // The remove mark: an SVG icon ("<set>:<icon>"); empty draws a plain cross.
        std::string RemoveIcon;
        std::string RemoveTooltip = "Remove";

        bool OnPointerMove(const UIPointerEvent& e) override;
        bool OnPointerUp(const UIPointerEvent& e) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

        // The area of the remove mark (empty without OnRemove).
        UIRect GetRemoveRect() const;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;

    private:
        static constexpr float kRemoveSize = 14.0f;
        static constexpr float kRemoveGap = 6.0f;
        bool m_OverRemove = false;
    };
}

#pragma once

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // Live UI Inspector / Widget Reflector overlay (like Chrome DevTools / Unreal Widget Reflector).
    // Push onto UIContext with Modal=false, DismissOnOutsideClick=false, TrapFocus=false to visualize
    // hovered element bounds, margins, padding, tag name, classes, and reflected properties.
    class UIInspectorOverlay : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIInspectorOverlay)
        UIInspectorOverlay();

        // Optional explicit target; when expired/null, automatically inspects the context's hovered element.
        WeakRef<UIElement> Target;
        bool ShowBoxModel = true;
        bool ShowInfoCard = true;

    protected:
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;
    };
}

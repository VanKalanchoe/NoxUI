#pragma once

#include <functional>

#include "NoxUI/Layout/UILayout.h"

namespace NoxUI
{
    // Which pane keeps its size in pixels when the splitter grows or shrinks (a side panel: the window's width goes to the other).
    enum class UISplitterFixedPane : uint8_t
    {
        None = 0, // both by SplitRatio
        First,
        Second
    };

    // Resizable 2-pane split container (horizontal or vertical): drag the divider between the panes.
    class UISplitter : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UISplitter)
        explicit UISplitter(UIOrientation orientation = UIOrientation::Horizontal, float splitRatio = 0.5f);

        void SetPanes(const Ref<UIElement>& first, const Ref<UIElement>& second);

        UIOrientation Orientation = UIOrientation::Horizontal;
        float SplitRatio = 0.5f;
        float DividerThickness = 6.0f;
        float MinPaneSize = 120.0f;
        // A side panel's width (or height) in pixels: FixedPaneSize, changed by dragging the divider. None: SplitRatio.
        UISplitterFixedPane FixedPane = UISplitterFixedPane::None;
        float FixedPaneSize = 240.0f;
        // When a drag of the divider ends (the host keeps SplitRatio / FixedPaneSize).
        std::function<void()> OnResizeEnd;

        UICursorShape GetCursorShape(const UIVec2& pos) const override;

        bool OnPointerMove(const UIPointerEvent& e) override;
        bool OnPointerLeave(const UIPointerEvent& e) override;
        bool OnPointerDown(const UIPointerEvent& e) override;
        bool OnPointerUp(const UIPointerEvent& e) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        UIRect ComputeDividerRect(const UIRect& contentRect) const;
        float FirstPaneSize(float usable) const;

        Ref<UIElement> m_First;
        Ref<UIElement> m_Second;
        bool m_Dragging = false;
        bool m_DividerHovered = false;
    };
}

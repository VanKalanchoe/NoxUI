#pragma once

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    enum class UIOrientation : uint8_t
    {
        Horizontal = 0,
        Vertical
    };

    // Stacks children horizontally (HBox) or vertically (VBox) with spacing and Fill weights.
    class UIStackBox : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIStackBox)
        explicit UIStackBox(UIOrientation orientation = UIOrientation::Vertical, float spacing = 6.0f);

        UIOrientation Orientation = UIOrientation::Vertical;
        float Spacing = 6.0f;
        // A horizontal stack narrower than this (its content width) lays its children out one under the other instead (a bar of
        // controls that wraps in a narrow window instead of squeezing them). 0: never.
        float StackBelowWidth = 0.0f;
        // The gap between children laid out one under the other that way (below 0: Spacing).
        float StackedSpacing = -1.0f;
        // Whether the children go side by side at this content width (Orientation and StackBelowWidth).
        bool IsHorizontalAt(float contentWidth) const;
        float StackedGap() const;

        float ComputeHeightForWidth(float width) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        // Style: gap -> Spacing, metrics stack_below -> StackBelowWidth, stacked_gap -> StackedSpacing; divider: a line between
        // children (vertical stacks).
        void ApplyStyleLayout(const UIStyleBox& style) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;
    };

    // Godot-style 0..1 anchor layout for overlays and responsive game HUDs.
    class UIAnchorBox : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIAnchorBox)
        UIAnchorBox() = default;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
    };

    // Responsive grid container (collapses columns when MinColumnWidth > 0).
    class UIGridBox : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIGridBox)
        explicit UIGridBox(uint32_t columns = 2, float colSpacing = 6.0f, float rowSpacing = 6.0f);

        uint32_t Columns = 2;
        float ColumnSpacing = 6.0f;
        float RowSpacing = 6.0f;
        float MinColumnWidth = 0.0f;

        float ComputeHeightForWidth(float width) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;

        // Style: gap -> both spacings, metrics row_gap, min_column_width.
        void ApplyStyleLayout(const UIStyleBox& style) override;

    private:
        uint32_t ResolveColumnCount(float availWidth) const;
    };

    // WPF / NoesisGUI / CSS Grid container with Auto, Pixel, and Star track definitions plus row/column spans.
    class UIGrid : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIGrid)
        UIGrid() = default;
        UIGrid(std::vector<UIGridLength> columns, std::vector<UIGridLength> rows = {}, float colSpacing = 6.0f, float rowSpacing = 6.0f);

        std::vector<UIGridLength> ColumnDefs;
        std::vector<UIGridLength> RowDefs;
        float ColumnSpacing = 6.0f;
        float RowSpacing = 6.0f;
        // When true, children are placed sequentially left-to-right, top-to-bottom across ColumnDefs.
        // When false, children use their explicit GridRow / GridColumn / GridRowSpan / GridColumnSpan.
        bool AutoFlow = false;

        float ComputeHeightForWidth(float width) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        // Style: gap -> both spacings, metric row_gap.
        void ApplyStyleLayout(const UIStyleBox& style) override;
    };

    // WPF / NoesisGUI DockPanel: docks children to Left, Top, Right, Bottom, with optional LastChildFill.
    class UIDockPanel : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIDockPanel)
        explicit UIDockPanel(bool lastChildFill = true, float spacing = 0.0f);

        bool LastChildFill = true;
        float Spacing = 0.0f;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
    };

    // Anchor-aware canvas container supporting Godot-style UIAnchorPresets (Center, BottomRight, TopWide, FullRect, etc.).
    class UICanvas : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UICanvas)
        UICanvas() = default;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
    };

    // Z-stacked overlay container (Unreal UMG Overlay / SwiftUI ZStack): stacks children on top of each other respecting HAlign/VAlign.
    class UIOverlayBox : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIOverlayBox)
        UIOverlayBox() = default;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
    };

    // Invisible flexible spacer that absorbs remaining space in UIStackBox / UIDockPanel.
    class UISpacer : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UISpacer)
        explicit UISpacer(float flexWeight = 1.0f);
    };
}

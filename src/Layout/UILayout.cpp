#include "NoxUI/Layout/UILayout.h"
#include "NoxUI/Rendering/UIDrawList.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace NoxUI
{
    namespace
    {
        // The main-axis sizes of a stack's Fill children: `space` shared by FlexWeight, but none past its MaxSize on that axis
        // (plus its margin) -- what a capped child cannot take goes to the other Fill children, what none can take stays empty.
        std::vector<float> ShareFill(const std::vector<Ref<UIElement>>& children, float space, bool horiz)
        {
            std::vector<float> sizes(children.size(), 0.0f);
            std::vector<bool> open(children.size(), false);
            float openWeight = 0.0f;
            for (size_t i = 0; i < children.size(); ++i)
            {
                const auto& child = children[i];
                if (child->IsCollapsed() || (horiz ? child->WidthMode : child->HeightMode) != UISizeMode::Fill || child->FlexWeight <= 0.0f)
                    continue;
                open[i] = true;
                openWeight += child->FlexWeight;
            }
            float remaining = std::max(0.0f, space);
            for (bool capped = true; capped && openWeight > 0.0f;)
            {
                capped = false;
                for (size_t i = 0; i < children.size(); ++i)
                {
                    if (!open[i])
                        continue;
                    const auto& child = children[i];
                    const UIVec2 hi = child->LayoutMaxSize();
                    const float cap = horiz ? hi.x + child->Margin.Horizontal() : hi.y + child->Margin.Vertical();
                    if (remaining * (child->FlexWeight / openWeight) > cap)
                    {
                        sizes[i] = cap;
                        remaining -= cap;
                        openWeight -= child->FlexWeight;
                        open[i] = false;
                        capped = true;
                    }
                }
            }
            for (size_t i = 0; i < children.size(); ++i)
                if (open[i] && openWeight > 0.0f)
                    sizes[i] = remaining * (children[i]->FlexWeight / openWeight);
            return sizes;
        }
    }

    void UIStackBox::ApplyStyleLayout(const UIStyleBox& style)
    {
        if (style.Gap >= 0.0f)
            Spacing = style.Gap;
        StackBelowWidth = style.Metric("stack_below", StackBelowWidth);
        StackedSpacing = style.Metric("stacked_gap", StackedSpacing);
        StackedFullWidth = style.Metric("stacked_full_width", StackedFullWidth ? 1.0f : 0.0f) != 0.0f;
    }

    void UIStackBox::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
        const UIColor& line = GetStyle().DividerColor;
        if (line.a <= 0.0f)
            return;
        // A 1 px line in the middle of each gap between visible children: across a vertical stack (rows of a settings card), from
        // top to bottom in a horizontal one (columns side by side: a preview and its details).
        const bool across = !IsHorizontalAt(GetBounds().Width() - Padding.Horizontal());
        const UIRect& b = GetBounds();
        const UIElement* previous = nullptr;
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            // (a child whose style says divider_before: 0 stays with the one above it: a setting's details under it)
            if (previous && child->GetStyle().Metric("divider_before", 1.0f) != 0.0f)
            {
                if (across)
                {
                    const float y = std::floor((previous->GetBounds().Max.y + previous->Margin.Bottom + child->GetBounds().Min.y - child->Margin.Top) * 0.5f);
                    drawList.AddRoundedRect({ b.Min.x + Padding.Left, y }, { b.Max.x - Padding.Right, y + 1.0f }, line, glm::vec4(0.0f));
                }
                else
                {
                    const float x = std::floor((previous->GetBounds().Max.x + previous->Margin.Right + child->GetBounds().Min.x - child->Margin.Left) * 0.5f);
                    drawList.AddRoundedRect({ x, b.Min.y + Padding.Top }, { x + 1.0f, b.Max.y - Padding.Bottom }, line, glm::vec4(0.0f));
                }
            }
            previous = child.get();
        }
    }

    bool UIStackBox::IsHorizontalAt(float contentWidth) const
    {
        return Orientation == UIOrientation::Horizontal && !(StackBelowWidth > 0.0f && contentWidth < StackBelowWidth);
    }

    float UIStackBox::StackedGap() const
    {
        return Orientation == UIOrientation::Horizontal && StackedSpacing >= 0.0f ? StackedSpacing : Spacing;
    }

    UIStackBox::UIStackBox(UIOrientation orientation, float spacing)
        : Orientation(orientation), Spacing(spacing)
    {
    }

    float UIStackBox::ComputeHeightForWidth(float width)
    {
        if (HeightMode == UISizeMode::Fixed)
            return FixedSize.y;

        const float innerW = std::max(0.0f, width - Padding.Horizontal());
        if (IsHorizontalAt(innerW))
        {
            float fixedW = 0.0f;
            float totalFlex = 0.0f;
            size_t visibleCount = 0;
            for (const auto& child : GetChildren())
            {
                if (child->IsCollapsed())
                    continue;
                if (child->WidthMode == UISizeMode::Fill)
                    totalFlex += std::max(0.0f, child->FlexWeight);
                else
                    fixedW += child->GetDesiredSize().x;
                ++visibleCount;
            }
            const float totalSpacing = visibleCount > 1 ? Spacing * static_cast<float>(visibleCount - 1) : 0.0f;
            const float flexSpace = std::max(0.0f, innerW - fixedW - totalSpacing);
            const float shrinkScale = (fixedW > 0.0f && innerW < fixedW + totalSpacing)
                ? std::max(0.0f, innerW - totalSpacing) / fixedW
                : 1.0f;

            const std::vector<float> fill = ShareFill(GetChildren(), flexSpace, true);
            float maxH = 0.0f;
            for (size_t i = 0; i < GetChildren().size(); ++i)
            {
                const auto& child = GetChildren()[i];
                if (child->IsCollapsed())
                    continue;
                float slotW = child->GetDesiredSize().x * shrinkScale;
                if (child->WidthMode == UISizeMode::Fill && totalFlex > 0.0f)
                    slotW = fill[i];
                const float cw = std::max(0.0f, slotW - child->Margin.Horizontal());
                maxH = std::max(maxH, child->HeightForWidth(cw) + child->Margin.Vertical());
            }
            return maxH + Padding.Vertical();
        }

        float totalH = 0.0f;
        size_t visibleCount = 0;
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            const float cw = std::max(0.0f, innerW - child->Margin.Horizontal());
            totalH += child->HeightForWidth(cw) + child->Margin.Vertical();
            ++visibleCount;
        }
        if (visibleCount > 1)
            totalH += StackedGap() * static_cast<float>(visibleCount - 1);
        return totalH + Padding.Vertical();
    }

    UIVec2 UIStackBox::ComputeDesiredSize()
    {
        const bool horiz = (Orientation == UIOrientation::Horizontal);
        float mainSum = 0.0f;
        float crossMax = 0.0f;
        size_t visibleCount = 0;

        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            const UIVec2 d = child->Measure();
            mainSum += horiz ? d.x : d.y;
            crossMax = std::max(crossMax, horiz ? d.y : d.x);
            ++visibleCount;
        }

        if (visibleCount > 1)
            mainSum += Spacing * static_cast<float>(visibleCount - 1);

        UIVec2 content = horiz ? UIVec2{ mainSum, crossMax } : UIVec2{ crossMax, mainSum };
        return { content.x + Padding.Horizontal(), content.y + Padding.Vertical() };
    }

    float UIStackBox::MinimumWidth()
    {
        // Side by side: the children's minimums and the gaps between them; one under the other (a vertical stack, or a horizontal
        // one that wraps below StackBelowWidth): the widest child's.
        const bool sideBySide = Orientation == UIOrientation::Horizontal && StackBelowWidth <= 0.0f;
        float width = 0.0f;
        size_t visibleCount = 0;
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            const float w = child->MinimumWidth() + child->Margin.Horizontal();
            width = sideBySide ? width + w : std::max(width, w);
            ++visibleCount;
        }
        if (sideBySide && visibleCount > 1)
            width += Spacing * static_cast<float>(visibleCount - 1);
        return std::max(LayoutMinSize().x, width + Padding.Horizontal());
    }

    void UIStackBox::ArrangeChildren(const UIRect& contentRect)
    {
        const bool horiz = IsHorizontalAt(contentRect.Width());
        const float spacing = horiz ? Spacing : StackedGap();
        const auto& children = GetChildren();
        m_ArrangedStacked = Orientation == UIOrientation::Horizontal && !horiz;

        float fixedMain = 0.0f;
        float totalFlex = 0.0f;
        size_t visibleCount = 0;

        auto computeFixedMain = [&](const Ref<UIElement>& child) -> float
        {
            if (horiz)
                return child->GetDesiredSize().x;
            if (child->HeightMode == UISizeMode::Auto)
            {
                const float cw = std::max(0.0f, contentRect.Width() - child->Margin.Horizontal());
                return child->HeightForWidth(cw) + child->Margin.Vertical();
            }
            return child->GetDesiredSize().y;
        };

        for (const auto& child : children)
        {
            if (child->IsCollapsed())
                continue;
            const UISizeMode mainMode = horiz ? child->WidthMode : child->HeightMode;
            if (mainMode == UISizeMode::Fill)
                totalFlex += std::max(0.0f, child->FlexWeight);
            else
                fixedMain += computeFixedMain(child);
            ++visibleCount;
        }

        const float totalSpacing = visibleCount > 1 ? spacing * static_cast<float>(visibleCount - 1) : 0.0f;
        const float availableMain = horiz ? contentRect.Width() : contentRect.Height();
        const float flexSpace = std::max(0.0f, availableMain - fixedMain - totalSpacing);
        const float shrinkScale = (fixedMain > 0.0f && availableMain < fixedMain + totalSpacing)
            ? std::max(0.0f, availableMain - totalSpacing) / fixedMain
            : 1.0f;

        const std::vector<float> fill = ShareFill(children, flexSpace, horiz);
        float cursor = horiz ? contentRect.Min.x : contentRect.Min.y;
        for (size_t index = 0; index < children.size(); ++index)
        {
            const auto& child = children[index];
            if (child->IsCollapsed())
                continue;

            const UISizeMode mainMode = horiz ? child->WidthMode : child->HeightMode;
            const UIVec2 desired = child->GetDesiredSize();
            float childMain = computeFixedMain(child) * shrinkScale;
            if (mainMode == UISizeMode::Fill && totalFlex > 0.0f)
                childMain = fill[index];

            UIRect slot = contentRect;
            if (horiz)
            {
                slot.Min.x = cursor;
                slot.Max.x = cursor + childMain;

                if (child->HeightMode == UISizeMode::Fixed || (child->VAlign != UIAlignment::Stretch && child->HeightMode != UISizeMode::Fill))
                {
                    const float cw = std::max(0.0f, childMain - child->Margin.Horizontal());
                    const float childH = child->HeightForWidth(cw) + child->Margin.Vertical();
                    const float h = std::min(childH, contentRect.Height());
                    if (child->VAlign == UIAlignment::Center)
                        slot.Min.y = contentRect.Min.y + (contentRect.Height() - h) * 0.5f;
                    else if (child->VAlign == UIAlignment::End)
                        slot.Min.y = contentRect.Max.y - h;
                    slot.Max.y = slot.Min.y + h;
                }
                // A child as high as the row never grows past its MaxSize (placed by its VAlign).
                const float maxH = child->MaxSize.y + child->Margin.Vertical();
                if (slot.Height() > maxH)
                {
                    if (child->VAlign == UIAlignment::Center)
                        slot.Min.y += (slot.Height() - maxH) * 0.5f;
                    else if (child->VAlign == UIAlignment::End)
                        slot.Min.y = slot.Max.y - maxH;
                    slot.Max.y = slot.Min.y + maxH;
                }
            }
            else
            {
                slot.Min.y = cursor;
                slot.Max.y = cursor + childMain;

                if (child->WidthMode == UISizeMode::Fixed || (child->HAlign != UIAlignment::Stretch && child->WidthMode != UISizeMode::Fill))
                {
                    const float w = std::min(desired.x, contentRect.Width());
                    if (child->HAlign == UIAlignment::Center)
                        slot.Min.x = contentRect.Min.x + (contentRect.Width() - w) * 0.5f;
                    else if (child->HAlign == UIAlignment::End)
                        slot.Min.x = contentRect.Max.x - w;
                    slot.Max.x = slot.Min.x + w;
                }
                // A child as wide as the column never grows past its MaxSize (placed by its HAlign): a settings page's rows stay
                // readable in a wide window instead of stretching their fields across it. (A horizontal stack laid out one under
                // the other with StackedFullWidth: the whole width.)
                const bool fullWidth = ChildrenSpanFullWidth();
                const float maxW = child->MaxSize.x + child->Margin.Horizontal();
                if (!fullWidth && slot.Width() > maxW)
                {
                    if (child->HAlign == UIAlignment::Center)
                        slot.Min.x += (slot.Width() - maxW) * 0.5f;
                    else if (child->HAlign == UIAlignment::End)
                        slot.Min.x = slot.Max.x - maxW;
                    slot.Max.x = slot.Min.x + maxW;
                }
            }

            child->Arrange(slot);
            cursor += childMain + spacing;
        }
    }

    UIVec2 UIAnchorBox::ComputeDesiredSize()
    {
        UIVec2 maxSize{ 0.0f, 0.0f };
        for (const auto& child : GetChildren())
        {
            if (child->Visible)
                maxSize = glm::max(maxSize, child->Measure());
        }
        return { maxSize.x + Padding.Horizontal(), maxSize.y + Padding.Vertical() };
    }

    void UIAnchorBox::ArrangeChildren(const UIRect& contentRect)
    {
        const UIVec2 parentSize = contentRect.Size();
        for (const auto& child : GetChildren())
        {
            if (!child->Visible)
                continue;

            const UIVec2 aMin = glm::clamp(child->AnchorMin, UIVec2(0.0f), UIVec2(1.0f));
            const UIVec2 aMax = glm::clamp(child->AnchorMax, aMin, UIVec2(1.0f));

            UIRect rect;
            rect.Min = contentRect.Min + aMin * parentSize + UIVec2(child->AnchorOffsets.Left, child->AnchorOffsets.Top);
            rect.Max = contentRect.Min + aMax * parentSize - UIVec2(child->AnchorOffsets.Right, child->AnchorOffsets.Bottom);

            // If anchored to a single point on an axis, size to desired size from that anchor point.
            const UIVec2 desired = child->GetDesiredSize();
            if (aMin.x == aMax.x)
                rect.Max.x = rect.Min.x + desired.x;
            if (aMin.y == aMax.y)
                rect.Max.y = rect.Min.y + desired.y;

            rect.Max = glm::max(rect.Max, rect.Min);
            child->Arrange(rect);
        }
    }

    void UIGridBox::ApplyStyleLayout(const UIStyleBox& style)
    {
        if (style.Gap >= 0.0f)
            ColumnSpacing = RowSpacing = style.Gap;
        RowSpacing = style.Metric("row_gap", RowSpacing);
        MinColumnWidth = style.Metric("min_column_width", MinColumnWidth);
    }

    UIGridBox::UIGridBox(uint32_t columns, float colSpacing, float rowSpacing)
        : Columns(std::max(1u, columns)), ColumnSpacing(colSpacing), RowSpacing(rowSpacing)
    {
        ClipChildren = true;
    }

    uint32_t UIGridBox::ResolveColumnCount(float availWidth) const
    {
        const uint32_t maxCols = std::max(1u, Columns);
        if (MinColumnWidth <= 0.0f || availWidth <= 0.0f)
            return maxCols;
        const uint32_t fit = static_cast<uint32_t>((availWidth + ColumnSpacing) / (MinColumnWidth + ColumnSpacing));
        return std::clamp(fit, 1u, maxCols);
    }

    float UIGridBox::ComputeHeightForWidth(float width)
    {
        const float contentW = std::max(0.0f, width - Padding.Horizontal());
        const uint32_t cols = ResolveColumnCount(contentW);
        const float totalColSpacing = cols > 1 ? ColumnSpacing * static_cast<float>(cols - 1) : 0.0f;
        const float cellW = std::max(1.0f, (contentW - totalColSpacing) / static_cast<float>(cols));

        std::vector<float> rowHeights;
        uint32_t idx = 0;
        for (const auto& child : GetChildren())
        {
            if (!child->Visible)
                continue;
            const uint32_t row = idx / cols;
            if (row >= rowHeights.size())
                rowHeights.resize(row + 1, 0.0f);
            const float cw = std::max(0.0f, cellW - child->Margin.Horizontal());
            rowHeights[row] = std::max(rowHeights[row], child->HeightForWidth(cw) + child->Margin.Vertical());
            ++idx;
        }
        const float totalH = std::accumulate(rowHeights.begin(), rowHeights.end(), 0.0f)
            + (rowHeights.size() > 1 ? RowSpacing * static_cast<float>(rowHeights.size() - 1) : 0.0f);
        return totalH + Padding.Vertical();
    }

    UIVec2 UIGridBox::ComputeDesiredSize()
    {
        float availW = GetBounds().Width() > 1.0f ? std::max(1.0f, GetBounds().Width() - Padding.Horizontal()) : 0.0f;
        if (availW <= 0.0f)
        {
            for (const UIElement* p = GetParent(); p; p = p->GetParent())
            {
                if (p->GetBounds().Width() > 1.0f)
                {
                    availW = std::max(1.0f, p->GetBounds().Width() - p->Padding.Horizontal() - Padding.Horizontal());
                    break;
                }
            }
        }
        const uint32_t cols = ResolveColumnCount(availW);
        std::vector<float> colWidths(cols, 0.0f);
        std::vector<float> rowHeights;

        uint32_t idx = 0;
        for (const auto& child : GetChildren())
        {
            if (!child->Visible)
                continue;
            const UIVec2 d = child->Measure();
            const uint32_t col = idx % cols;
            const uint32_t row = idx / cols;
            if (row >= rowHeights.size())
                rowHeights.resize(row + 1, 0.0f);
            colWidths[col] = std::max(colWidths[col], d.x);
            rowHeights[row] = std::max(rowHeights[row], d.y);
            ++idx;
        }

        const float totalW = std::accumulate(colWidths.begin(), colWidths.end(), 0.0f)
            + (cols > 1 ? ColumnSpacing * static_cast<float>(cols - 1) : 0.0f);
        const float totalH = std::accumulate(rowHeights.begin(), rowHeights.end(), 0.0f)
            + (rowHeights.size() > 1 ? RowSpacing * static_cast<float>(rowHeights.size() - 1) : 0.0f);

        return { totalW + Padding.Horizontal(), totalH + Padding.Vertical() };
    }

    void UIGridBox::ArrangeChildren(const UIRect& contentRect)
    {
        const uint32_t cols = ResolveColumnCount(contentRect.Width());
        const float totalColSpacing = cols > 1 ? ColumnSpacing * static_cast<float>(cols - 1) : 0.0f;
        const float availW = std::max(0.0f, contentRect.Width() - totalColSpacing);

        std::vector<float> colWidths(cols, 0.0f);
        std::vector<float> rowHeights;
        uint32_t idx = 0;
        for (const auto& child : GetChildren())
        {
            if (!child->Visible)
                continue;
            const uint32_t col = idx % cols;
            const uint32_t row = idx / cols;
            if (row >= rowHeights.size())
                rowHeights.resize(row + 1, 0.0f);
            const UIVec2 d = child->GetDesiredSize();
            colWidths[col] = std::max(colWidths[col], d.x);
            rowHeights[row] = std::max(rowHeights[row], d.y);
            ++idx;
        }

        const float desiredTotalW = std::accumulate(colWidths.begin(), colWidths.end(), 0.0f);
        if (desiredTotalW <= 0.0f || MinColumnWidth > 0.0f)
        {
            const float equalW = availW / static_cast<float>(cols);
            std::fill(colWidths.begin(), colWidths.end(), equalW);
        }
        else if (availW >= desiredTotalW)
        {
            const float extraPerCol = (availW - desiredTotalW) / static_cast<float>(cols);
            for (float& w : colWidths)
                w += extraPerCol;
        }
        else
        {
            const float scale = availW / desiredTotalW;
            for (float& w : colWidths)
                w *= scale;
        }

        // Recompute row heights using actual column widths so wrapping children fit properly.
        {
            std::fill(rowHeights.begin(), rowHeights.end(), 0.0f);
            idx = 0;
            for (const auto& child : GetChildren())
            {
                if (!child->Visible)
                    continue;
                const uint32_t col = idx % cols;
                const uint32_t row = idx / cols;
                const float cw = std::max(0.0f, colWidths[col] - child->Margin.Horizontal());
                rowHeights[row] = std::max(rowHeights[row], child->HeightForWidth(cw) + child->Margin.Vertical());
                ++idx;
            }
        }

        std::vector<float> colX(cols, contentRect.Min.x);
        for (uint32_t c = 1; c < cols; ++c)
            colX[c] = colX[c - 1] + colWidths[c - 1] + ColumnSpacing;

        std::vector<float> rowY(rowHeights.size(), contentRect.Min.y);
        for (size_t r = 1; r < rowHeights.size(); ++r)
            rowY[r] = rowY[r - 1] + rowHeights[r - 1] + RowSpacing;

        idx = 0;
        for (const auto& child : GetChildren())
        {
            if (!child->Visible)
                continue;
            const uint32_t col = idx % cols;
            const uint32_t row = idx / cols;
            child->Arrange({ { colX[col], rowY[row] }, { colX[col] + colWidths[col], rowY[row] + rowHeights[row] } });
            ++idx;
        }
    }

    void UIStackBox::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Orientation, Spacing, StackBelowWidth, StackedSpacing, StackedFullWidth);
    }

    void UIAnchorBox::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
    }

    void UIGridBox::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Columns, ColumnSpacing, RowSpacing, MinColumnWidth);
    }

    // -------------------------------------------------------------------------
    // UIGrid (Auto / Pixel / Star tracks + row/column spans)
    // -------------------------------------------------------------------------
    namespace
    {
        struct GridPlacement
        {
            UIElement* Child = nullptr;
            uint32_t Row = 0;
            uint32_t Col = 0;
            uint32_t RowSpan = 1;
            uint32_t ColSpan = 1;
        };

        void ResolveGridTracks(
            const std::vector<UIGridLength>& defs,
            uint32_t trackCount,
            float availSpace,
            float spacing,
            const std::vector<float>& autoSizes,
            std::vector<float>& outSizes)
        {
            outSizes.assign(trackCount, 0.0f);
            float used = 0.0f;
            float totalStar = 0.0f;
            for (uint32_t i = 0; i < trackCount; ++i)
            {
                const UIGridLength len = i < defs.size() ? defs[i] : UIGridLength::Auto();
                if (len.Type == UIGridLength::Unit::Pixel)
                {
                    outSizes[i] = std::max(0.0f, len.Value);
                    used += outSizes[i];
                }
                else if (len.Type == UIGridLength::Unit::Auto)
                {
                    outSizes[i] = i < autoSizes.size() ? autoSizes[i] : 0.0f;
                    used += outSizes[i];
                }
                else
                {
                    totalStar += std::max(0.0f, len.Value);
                }
            }
            const float totalSpacing = trackCount > 1 ? spacing * static_cast<float>(trackCount - 1) : 0.0f;
            const float rem = std::max(0.0f, availSpace - used - totalSpacing);
            if (totalStar > 0.0f)
            {
                for (uint32_t i = 0; i < trackCount; ++i)
                {
                    const UIGridLength len = i < defs.size() ? defs[i] : UIGridLength::Auto();
                    if (len.Type == UIGridLength::Unit::Star)
                        outSizes[i] = rem * (std::max(0.0f, len.Value) / totalStar);
                }
            }
        }
    }

    void UIGrid::ApplyStyleLayout(const UIStyleBox& style)
    {
        if (style.Gap >= 0.0f)
            ColumnSpacing = RowSpacing = style.Gap;
        RowSpacing = style.Metric("row_gap", RowSpacing);
    }

    UIGrid::UIGrid(std::vector<UIGridLength> columns, std::vector<UIGridLength> rows, float colSpacing, float rowSpacing)
        : ColumnDefs(std::move(columns)), RowDefs(std::move(rows)), ColumnSpacing(colSpacing), RowSpacing(rowSpacing)
    {
    }

    float UIGrid::ComputeHeightForWidth(float width)
    {
        if (HeightMode == UISizeMode::Fixed)
            return FixedSize.y;

        const uint32_t colCount = std::max<uint32_t>(1u, static_cast<uint32_t>(ColumnDefs.size()));
        std::vector<GridPlacement> items;
        uint32_t maxRow = static_cast<uint32_t>(RowDefs.size());
        uint32_t flowIdx = 0;
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            GridPlacement p{};
            p.Child = child.get();
            if (AutoFlow)
            {
                p.Col = flowIdx % colCount;
                p.Row = flowIdx / colCount;
                p.ColSpan = 1;
                p.RowSpan = 1;
                ++flowIdx;
            }
            else
            {
                p.Col = std::min(child->GridColumn, colCount - 1);
                p.Row = child->GridRow;
                p.ColSpan = std::clamp(child->GridColumnSpan, 1u, colCount - p.Col);
                p.RowSpan = std::max(1u, child->GridRowSpan);
            }
            maxRow = std::max(maxRow, p.Row + p.RowSpan);
            items.push_back(p);
        }
        const uint32_t rowCount = std::max(1u, maxRow);

        std::vector<float> autoCols(colCount, 0.0f);
        for (const GridPlacement& p : items)
        {
            if (p.ColSpan == 1)
                autoCols[p.Col] = std::max(autoCols[p.Col], p.Child->GetDesiredSize().x);
        }

        const float innerW = std::max(0.0f, width - Padding.Horizontal());
        std::vector<float> colW;
        ResolveGridTracks(ColumnDefs, colCount, innerW, ColumnSpacing, autoCols, colW);

        std::vector<float> rowH(rowCount, 0.0f);
        for (uint32_t r = 0; r < rowCount; ++r)
        {
            if (r < RowDefs.size() && RowDefs[r].Type == UIGridLength::Unit::Pixel)
                rowH[r] = std::max(0.0f, RowDefs[r].Value);
        }
        for (const GridPlacement& p : items)
        {
            if (p.RowSpan != 1)
                continue;
            float spanW = 0.0f;
            for (uint32_t c = 0; c < p.ColSpan; ++c)
                spanW += colW[p.Col + c];
            if (p.ColSpan > 1)
                spanW += ColumnSpacing * static_cast<float>(p.ColSpan - 1);
            const float cw = std::max(0.0f, spanW - p.Child->Margin.Horizontal());
            const float h = p.Child->HeightForWidth(cw) + p.Child->Margin.Vertical();
            if (p.Row >= RowDefs.size() || RowDefs[p.Row].Type != UIGridLength::Unit::Pixel)
                rowH[p.Row] = std::max(rowH[p.Row], h);
        }

        const float totalH = std::accumulate(rowH.begin(), rowH.end(), 0.0f)
            + (rowCount > 1 ? RowSpacing * static_cast<float>(rowCount - 1) : 0.0f);
        return totalH + Padding.Vertical();
    }

    UIVec2 UIGrid::ComputeDesiredSize()
    {
        const uint32_t colCount = std::max<uint32_t>(1u, static_cast<uint32_t>(ColumnDefs.size()));
        std::vector<GridPlacement> items;
        uint32_t maxRow = static_cast<uint32_t>(RowDefs.size());
        uint32_t flowIdx = 0;
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            child->Measure();
            GridPlacement p{};
            p.Child = child.get();
            if (AutoFlow)
            {
                p.Col = flowIdx % colCount;
                p.Row = flowIdx / colCount;
                p.ColSpan = 1;
                p.RowSpan = 1;
                ++flowIdx;
            }
            else
            {
                p.Col = std::min(child->GridColumn, colCount - 1);
                p.Row = child->GridRow;
                p.ColSpan = std::clamp(child->GridColumnSpan, 1u, colCount - p.Col);
                p.RowSpan = std::max(1u, child->GridRowSpan);
            }
            maxRow = std::max(maxRow, p.Row + p.RowSpan);
            items.push_back(p);
        }
        const uint32_t rowCount = std::max(1u, maxRow);

        std::vector<float> colW(colCount, 0.0f);
        std::vector<float> rowH(rowCount, 0.0f);
        for (uint32_t c = 0; c < colCount; ++c)
            if (c < ColumnDefs.size() && ColumnDefs[c].Type == UIGridLength::Unit::Pixel)
                colW[c] = std::max(0.0f, ColumnDefs[c].Value);
        for (uint32_t r = 0; r < rowCount; ++r)
            if (r < RowDefs.size() && RowDefs[r].Type == UIGridLength::Unit::Pixel)
                rowH[r] = std::max(0.0f, RowDefs[r].Value);

        for (const GridPlacement& p : items)
        {
            const UIVec2 d = p.Child->GetDesiredSize();
            if (p.ColSpan == 1 && (p.Col >= ColumnDefs.size() || ColumnDefs[p.Col].Type != UIGridLength::Unit::Pixel))
                colW[p.Col] = std::max(colW[p.Col], d.x);
            if (p.RowSpan == 1 && (p.Row >= RowDefs.size() || RowDefs[p.Row].Type != UIGridLength::Unit::Pixel))
                rowH[p.Row] = std::max(rowH[p.Row], d.y);
        }

        const float totalW = std::accumulate(colW.begin(), colW.end(), 0.0f)
            + (colCount > 1 ? ColumnSpacing * static_cast<float>(colCount - 1) : 0.0f);
        const float totalH = std::accumulate(rowH.begin(), rowH.end(), 0.0f)
            + (rowCount > 1 ? RowSpacing * static_cast<float>(rowCount - 1) : 0.0f);
        return { totalW + Padding.Horizontal(), totalH + Padding.Vertical() };
    }

    void UIGrid::ArrangeChildren(const UIRect& contentRect)
    {
        const uint32_t colCount = std::max<uint32_t>(1u, static_cast<uint32_t>(ColumnDefs.size()));
        std::vector<GridPlacement> items;
        uint32_t maxRow = static_cast<uint32_t>(RowDefs.size());
        uint32_t flowIdx = 0;
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            GridPlacement p{};
            p.Child = child.get();
            if (AutoFlow)
            {
                p.Col = flowIdx % colCount;
                p.Row = flowIdx / colCount;
                p.ColSpan = 1;
                p.RowSpan = 1;
                ++flowIdx;
            }
            else
            {
                p.Col = std::min(child->GridColumn, colCount - 1);
                p.Row = child->GridRow;
                p.ColSpan = std::clamp(child->GridColumnSpan, 1u, colCount - p.Col);
                p.RowSpan = std::max(1u, child->GridRowSpan);
            }
            maxRow = std::max(maxRow, p.Row + p.RowSpan);
            items.push_back(p);
        }
        const uint32_t rowCount = std::max(1u, maxRow);

        std::vector<float> autoCols(colCount, 0.0f);
        for (const GridPlacement& p : items)
        {
            if (p.ColSpan == 1)
                autoCols[p.Col] = std::max(autoCols[p.Col], p.Child->GetDesiredSize().x);
        }
        std::vector<float> colW;
        ResolveGridTracks(ColumnDefs, colCount, contentRect.Width(), ColumnSpacing, autoCols, colW);

        std::vector<float> autoRows(rowCount, 0.0f);
        for (const GridPlacement& p : items)
        {
            if (p.RowSpan == 1)
            {
                float spanW = 0.0f;
                for (uint32_t c = 0; c < p.ColSpan; ++c)
                    spanW += colW[p.Col + c];
                if (p.ColSpan > 1)
                    spanW += ColumnSpacing * static_cast<float>(p.ColSpan - 1);
                const float cw = std::max(0.0f, spanW - p.Child->Margin.Horizontal());
                autoRows[p.Row] = std::max(autoRows[p.Row], p.Child->HeightForWidth(cw) + p.Child->Margin.Vertical());
            }
        }
        std::vector<float> rowH;
        ResolveGridTracks(RowDefs, rowCount, contentRect.Height(), RowSpacing, autoRows, rowH);

        std::vector<float> colX(colCount, contentRect.Min.x);
        for (uint32_t c = 1; c < colCount; ++c)
            colX[c] = colX[c - 1] + colW[c - 1] + ColumnSpacing;

        std::vector<float> rowY(rowCount, contentRect.Min.y);
        for (uint32_t r = 1; r < rowCount; ++r)
            rowY[r] = rowY[r - 1] + rowH[r - 1] + RowSpacing;

        for (const GridPlacement& p : items)
        {
            float cellW = 0.0f;
            for (uint32_t c = 0; c < p.ColSpan; ++c)
                cellW += colW[p.Col + c];
            if (p.ColSpan > 1)
                cellW += ColumnSpacing * static_cast<float>(p.ColSpan - 1);

            float cellH = 0.0f;
            for (uint32_t r = 0; r < p.RowSpan; ++r)
                cellH += rowH[p.Row + r];
            if (p.RowSpan > 1)
                cellH += RowSpacing * static_cast<float>(p.RowSpan - 1);

            UIRect slot{
                { colX[p.Col], rowY[p.Row] },
                { colX[p.Col] + cellW, rowY[p.Row] + cellH }
            };

            const UIVec2 desired = p.Child->GetDesiredSize();
            if (p.Child->WidthMode == UISizeMode::Fixed || (p.Child->HAlign != UIAlignment::Stretch && p.Child->WidthMode != UISizeMode::Fill))
            {
                const float w = std::min(desired.x, cellW);
                if (p.Child->HAlign == UIAlignment::Center)
                    slot.Min.x += (cellW - w) * 0.5f;
                else if (p.Child->HAlign == UIAlignment::End)
                    slot.Min.x = slot.Max.x - w;
                slot.Max.x = slot.Min.x + w;
            }
            if (p.Child->HeightMode == UISizeMode::Fixed || (p.Child->VAlign != UIAlignment::Stretch && p.Child->HeightMode != UISizeMode::Fill))
            {
                const float cw = std::max(0.0f, slot.Width() - p.Child->Margin.Horizontal());
                const float h = std::min(p.Child->HeightForWidth(cw) + p.Child->Margin.Vertical(), cellH);
                if (p.Child->VAlign == UIAlignment::Center)
                    slot.Min.y += (cellH - h) * 0.5f;
                else if (p.Child->VAlign == UIAlignment::End)
                    slot.Min.y = slot.Max.y - h;
                slot.Max.y = slot.Min.y + h;
            }

            p.Child->Arrange(slot);
        }
    }

    void UIGrid::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(ColumnDefs, RowDefs, ColumnSpacing, RowSpacing, AutoFlow);
    }

    // -------------------------------------------------------------------------
    // UIDockPanel
    // -------------------------------------------------------------------------
    UIDockPanel::UIDockPanel(bool lastChildFill, float spacing)
        : LastChildFill(lastChildFill), Spacing(spacing)
    {
    }

    UIVec2 UIDockPanel::ComputeDesiredSize()
    {
        float accW = 0.0f;
        float accH = 0.0f;
        float maxW = 0.0f;
        float maxH = 0.0f;

        std::vector<UIElement*> active;
        for (const auto& child : GetChildren())
            if (!child->IsCollapsed())
                active.push_back(child.get());

        for (size_t i = 0; i < active.size(); ++i)
        {
            UIElement* child = active[i];
            const UIVec2 d = child->Measure();
            const bool isLast = (i + 1 == active.size());
            const UIDock dock = (isLast && LastChildFill) ? UIDock::Fill : child->Dock;

            if (dock == UIDock::Left || dock == UIDock::Right)
            {
                maxH = std::max(maxH, accH + d.y);
                accW += d.x + (isLast ? 0.0f : Spacing);
            }
            else if (dock == UIDock::Top || dock == UIDock::Bottom)
            {
                maxW = std::max(maxW, accW + d.x);
                accH += d.y + (isLast ? 0.0f : Spacing);
            }
            else
            {
                maxW = std::max(maxW, accW + d.x);
                maxH = std::max(maxH, accH + d.y);
            }
        }
        maxW = std::max(maxW, accW);
        maxH = std::max(maxH, accH);
        return { maxW + Padding.Horizontal(), maxH + Padding.Vertical() };
    }

    void UIDockPanel::ArrangeChildren(const UIRect& contentRect)
    {
        std::vector<UIElement*> active;
        for (const auto& child : GetChildren())
            if (!child->IsCollapsed())
                active.push_back(child.get());

        UIRect rem = contentRect;
        for (size_t i = 0; i < active.size(); ++i)
        {
            UIElement* child = active[i];
            const bool isLast = (i + 1 == active.size());
            const UIDock dock = (isLast && LastChildFill) ? UIDock::Fill : child->Dock;
            const UIVec2 d = child->GetDesiredSize();
            const float gap = isLast ? 0.0f : Spacing;

            UIRect slot = rem;
            switch (dock)
            {
            case UIDock::Left:
            {
                const float w = std::min(d.x, rem.Width());
                slot.Max.x = rem.Min.x + w;
                rem.Min.x = std::min(rem.Max.x, slot.Max.x + gap);
                break;
            }
            case UIDock::Right:
            {
                const float w = std::min(d.x, rem.Width());
                slot.Min.x = rem.Max.x - w;
                rem.Max.x = std::max(rem.Min.x, slot.Min.x - gap);
                break;
            }
            case UIDock::Top:
            {
                const float cw = std::max(0.0f, rem.Width() - child->Margin.Horizontal());
                const float h = std::min(child->HeightForWidth(cw) + child->Margin.Vertical(), rem.Height());
                slot.Max.y = rem.Min.y + h;
                rem.Min.y = std::min(rem.Max.y, slot.Max.y + gap);
                break;
            }
            case UIDock::Bottom:
            {
                const float cw = std::max(0.0f, rem.Width() - child->Margin.Horizontal());
                const float h = std::min(child->HeightForWidth(cw) + child->Margin.Vertical(), rem.Height());
                slot.Min.y = rem.Max.y - h;
                rem.Max.y = std::max(rem.Min.y, slot.Min.y - gap);
                break;
            }
            case UIDock::Fill:
                break;
            }

            // Respect explicit FixedSize / alignment inside the allocated dock slot (WPF / NoesisGUI behavior).
            if (child->WidthMode == UISizeMode::Fixed || (child->HAlign != UIAlignment::Stretch && child->WidthMode != UISizeMode::Fill && dock != UIDock::Left && dock != UIDock::Right))
            {
                const float sw = slot.Width();
                const float w = std::min(d.x, sw);
                if (child->HAlign == UIAlignment::Center)
                    slot.Min.x += (sw - w) * 0.5f;
                else if (child->HAlign == UIAlignment::End)
                    slot.Min.x = slot.Max.x - w;
                slot.Max.x = slot.Min.x + w;
            }
            if (child->HeightMode == UISizeMode::Fixed || (child->VAlign != UIAlignment::Stretch && child->HeightMode != UISizeMode::Fill && dock != UIDock::Top && dock != UIDock::Bottom))
            {
                const float sh = slot.Height();
                const float cw = std::max(0.0f, slot.Width() - child->Margin.Horizontal());
                const float h = std::min(child->HeightForWidth(cw) + child->Margin.Vertical(), sh);
                if (child->VAlign == UIAlignment::Center)
                    slot.Min.y += (sh - h) * 0.5f;
                else if (child->VAlign == UIAlignment::End)
                    slot.Min.y = slot.Max.y - h;
                slot.Max.y = slot.Min.y + h;
            }
            child->Arrange(slot);
        }
    }

    void UIDockPanel::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(LastChildFill, Spacing);
    }

    // -------------------------------------------------------------------------
    // UICanvas (Anchor-preset-aware positioning)
    // -------------------------------------------------------------------------
    UIVec2 UICanvas::ComputeDesiredSize()
    {
        UIVec2 maxSize{ 0.0f, 0.0f };
        for (const auto& child : GetChildren())
            if (!child->IsCollapsed())
                maxSize = glm::max(maxSize, child->Measure());
        return { maxSize.x + Padding.Horizontal(), maxSize.y + Padding.Vertical() };
    }

    void UICanvas::ArrangeChildren(const UIRect& contentRect)
    {
        const UIVec2 parentSize = contentRect.Size();
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;

            const UIVec2 aMin = glm::clamp(child->AnchorMin, UIVec2(0.0f), UIVec2(1.0f));
            const UIVec2 aMax = glm::clamp(child->AnchorMax, aMin, UIVec2(1.0f));
            const UIVec2 desired = child->GetDesiredSize();

            UIRect rect;
            if (aMin.x == aMax.x)
            {
                const float anchorX = contentRect.Min.x + aMin.x * parentSize.x;
                rect.Min.x = anchorX - desired.x * aMin.x + child->AnchorOffsets.Left - child->AnchorOffsets.Right;
                rect.Max.x = rect.Min.x + desired.x;
            }
            else
            {
                rect.Min.x = contentRect.Min.x + aMin.x * parentSize.x + child->AnchorOffsets.Left;
                rect.Max.x = contentRect.Min.x + aMax.x * parentSize.x - child->AnchorOffsets.Right;
            }

            if (aMin.y == aMax.y)
            {
                const float anchorY = contentRect.Min.y + aMin.y * parentSize.y;
                rect.Min.y = anchorY - desired.y * aMin.y + child->AnchorOffsets.Top - child->AnchorOffsets.Bottom;
                rect.Max.y = rect.Min.y + desired.y;
            }
            else
            {
                rect.Min.y = contentRect.Min.y + aMin.y * parentSize.y + child->AnchorOffsets.Top;
                rect.Max.y = contentRect.Min.y + aMax.y * parentSize.y - child->AnchorOffsets.Bottom;
            }

            rect.Max = glm::max(rect.Max, rect.Min);
            child->Arrange(rect);
        }
    }

    void UICanvas::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
    }

    // -------------------------------------------------------------------------
    // UIOverlayBox (Z-stack)
    // -------------------------------------------------------------------------
    UIVec2 UIOverlayBox::ComputeDesiredSize()
    {
        UIVec2 maxSize{ 0.0f, 0.0f };
        for (const auto& child : GetChildren())
            if (!child->IsCollapsed())
                maxSize = glm::max(maxSize, child->Measure());
        return { maxSize.x + Padding.Horizontal(), maxSize.y + Padding.Vertical() };
    }

    void UIOverlayBox::ArrangeChildren(const UIRect& contentRect)
    {
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;

            const UIVec2 desired = child->GetDesiredSize();
            UIRect slot = contentRect;
            if (child->WidthMode == UISizeMode::Fixed || (child->HAlign != UIAlignment::Stretch && child->WidthMode != UISizeMode::Fill))
            {
                const float w = std::min(desired.x, contentRect.Width());
                if (child->HAlign == UIAlignment::Center)
                    slot.Min.x = contentRect.Min.x + (contentRect.Width() - w) * 0.5f;
                else if (child->HAlign == UIAlignment::End)
                    slot.Min.x = contentRect.Max.x - w;
                slot.Max.x = slot.Min.x + w;
            }
            if (child->HeightMode == UISizeMode::Fixed || (child->VAlign != UIAlignment::Stretch && child->HeightMode != UISizeMode::Fill))
            {
                const float cw = std::max(0.0f, slot.Width() - child->Margin.Horizontal());
                const float h = std::min(child->HeightForWidth(cw) + child->Margin.Vertical(), contentRect.Height());
                if (child->VAlign == UIAlignment::Center)
                    slot.Min.y = contentRect.Min.y + (contentRect.Height() - h) * 0.5f;
                else if (child->VAlign == UIAlignment::End)
                    slot.Min.y = contentRect.Max.y - h;
                slot.Max.y = slot.Min.y + h;
            }
            child->Arrange(slot);
        }
    }

    void UIOverlayBox::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
    }

    // -------------------------------------------------------------------------
    // UISpacer
    // -------------------------------------------------------------------------
    UISpacer::UISpacer(float flexWeight)
    {
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        FlexWeight = flexWeight;
        HitTestMode = UIHitTestMode::None;
        DrawBackground = false;
    }

    void UISpacer::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
    }
}

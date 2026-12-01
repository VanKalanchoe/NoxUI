#include "NoxUI/Widgets/UIItemsRepeater.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UIStateHash.h"

namespace NoxUI
{
    UIItemsRepeater::UIItemsRepeater()
    {
        StyleClass = "Panel";
        DrawBackground = false;
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Auto;
    }

    void UIItemsRepeater::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(ItemsSource, ItemTemplateXml, Orientation, Spacing, Columns, Selectable, SelectedIndex, SelectedPrefix, SelectionCommand, m_LastAppliedHash);
    }

    UIVec2 UIItemsRepeater::ComputeDesiredSize()
    {
        if (Columns > 1)
        {
            const int cols = std::max(1, Columns);
            std::vector<UIVec2> sizes;
            sizes.reserve(GetChildren().size());
            for (const auto& ch : GetChildren())
            {
                if (!ch->IsCollapsed())
                    sizes.push_back(ch->Measure());
            }

            if (sizes.empty())
                return { Padding.Horizontal(), Padding.Vertical() };

            const int rows = static_cast<int>((sizes.size() + static_cast<size_t>(cols) - 1) / static_cast<size_t>(cols));
            float maxColW = 0.0f;
            float totalH = 0.0f;
            for (int r = 0; r < rows; ++r)
            {
                float rowH = 0.0f;
                for (int c = 0; c < cols; ++c)
                {
                    const size_t idx = static_cast<size_t>(r * cols + c);
                    if (idx >= sizes.size())
                        break;
                    maxColW = std::max(maxColW, sizes[idx].x);
                    rowH = std::max(rowH, sizes[idx].y);
                }
                totalH += rowH;
                if (r + 1 < rows)
                    totalH += Spacing;
            }
            const float totalW = maxColW * static_cast<float>(cols) + Spacing * static_cast<float>(cols - 1);
            return { totalW + Padding.Horizontal(), totalH + Padding.Vertical() };
        }

        const bool horiz = (Orientation == UIOrientation::Horizontal);
        float mainSum = 0.0f;
        float crossMax = 0.0f;
        size_t visibleCount = 0;
        for (const auto& ch : GetChildren())
        {
            if (ch->IsCollapsed())
                continue;
            const UIVec2 d = ch->Measure();
            if (horiz)
            {
                mainSum += d.x;
                crossMax = std::max(crossMax, d.y);
            }
            else
            {
                mainSum += d.y;
                crossMax = std::max(crossMax, d.x);
            }
            ++visibleCount;
        }
        if (visibleCount > 1)
            mainSum += Spacing * static_cast<float>(visibleCount - 1);
        const UIVec2 inner = horiz ? UIVec2{ mainSum, crossMax } : UIVec2{ crossMax, mainSum };
        return { inner.x + Padding.Horizontal(), inner.y + Padding.Vertical() };
    }

    void UIItemsRepeater::ArrangeChildren(const UIRect& contentRect)
    {
        if (Columns > 1)
        {
            const int cols = std::max(1, Columns);
            std::vector<UIElement*> vis;
            vis.reserve(GetChildren().size());
            for (const auto& ch : GetChildren())
                if (!ch->IsCollapsed())
                    vis.push_back(ch.get());
            if (vis.empty())
                return;

            const float availW = std::max(0.0f, contentRect.Width() - Spacing * static_cast<float>(cols - 1));
            const float cellW = availW / static_cast<float>(cols);
            const int rows = static_cast<int>((vis.size() + static_cast<size_t>(cols) - 1) / static_cast<size_t>(cols));

            const bool fillHeight = (HeightMode == UISizeMode::Fill) && (contentRect.Height() > 1.0f);
            const float uniformRowH = fillHeight
                ? std::max(0.0f, contentRect.Height() - Spacing * static_cast<float>(rows - 1)) / static_cast<float>(rows)
                : 0.0f;

            float y = contentRect.Min.y;
            for (int r = 0; r < rows; ++r)
            {
                float rowH = uniformRowH;
                if (!fillHeight)
                {
                    for (int c = 0; c < cols; ++c)
                    {
                        const size_t idx = static_cast<size_t>(r * cols + c);
                        if (idx >= vis.size())
                            break;
                        rowH = std::max(rowH, vis[idx]->GetDesiredSize().y);
                    }
                }
                for (int c = 0; c < cols; ++c)
                {
                    const size_t idx = static_cast<size_t>(r * cols + c);
                    if (idx >= vis.size())
                        break;
                    const float x = contentRect.Min.x + static_cast<float>(c) * (cellW + Spacing);
                    const UIRect cell{ { x, y }, { x + cellW, y + rowH } };
                    vis[idx]->Arrange(cell);
                }
                y += rowH + Spacing;
            }
            return;
        }

        const bool horiz = (Orientation == UIOrientation::Horizontal);
        std::vector<UIElement*> vis;
        vis.reserve(GetChildren().size());
        float fixedSum = 0.0f;
        float fillWeightSum = 0.0f;
        for (const auto& ch : GetChildren())
        {
            if (ch->IsCollapsed())
                continue;
            vis.push_back(ch.get());
            const bool isFill = horiz ? (ch->WidthMode == UISizeMode::Fill) : (ch->HeightMode == UISizeMode::Fill);
            if (isFill)
                fillWeightSum += std::max(0.001f, ch->FlexWeight);
            else
            {
                const UIVec2 d = ch->GetDesiredSize();
                fixedSum += horiz ? d.x : d.y;
            }
        }
        if (vis.empty())
            return;

        const float totalGap = Spacing * static_cast<float>(vis.size() - 1);
        const float availMain = std::max(0.0f, (horiz ? contentRect.Width() : contentRect.Height()) - totalGap - fixedSum);

        float cursor = horiz ? contentRect.Min.x : contentRect.Min.y;
        for (size_t i = 0; i < vis.size(); ++i)
        {
            UIElement* ch = vis[i];
            const bool isFill = horiz ? (ch->WidthMode == UISizeMode::Fill) : (ch->HeightMode == UISizeMode::Fill);
            const UIVec2 d = ch->GetDesiredSize();
            float slotMain = isFill && fillWeightSum > 0.0f
                ? availMain * (std::max(0.001f, ch->FlexWeight) / fillWeightSum)
                : (horiz ? d.x : d.y);
            slotMain = std::max(0.0f, slotMain);

            UIRect slot{};
            if (horiz)
                slot = { { cursor, contentRect.Min.y }, { cursor + slotMain, contentRect.Max.y } };
            else
                slot = { { contentRect.Min.x, cursor }, { contentRect.Max.x, cursor + slotMain } };

            ch->Arrange(slot);
            cursor += slotMain + Spacing;
        }
    }
}

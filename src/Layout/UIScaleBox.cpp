#include "NoxUI/Layout/UIScaleBox.h"

#include <algorithm>
#include <cmath>

namespace NoxUI
{
    UIScaleBox::UIScaleBox(bool autoScale, UIVec2 referenceSize, float scaleMultiplier)
        : AutoScale(autoScale)
        , ReferenceSize(referenceSize)
        , ScaleMultiplier(scaleMultiplier)
    {
        StyleClass = "Surface";
        DrawBackground = false;
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        HitTestMode = UIHitTestMode::PassThrough;
    }

    float UIScaleBox::ComputeScaleForSize(const UIVec2& availSize) const
    {
        float s = ScaleMultiplier;
        if (AutoScale && ReferenceSize.x > 1.0f && ReferenceSize.y > 1.0f &&
            availSize.x > 1.0f && availSize.y > 1.0f)
        {
            const float refS = std::min(availSize.x / ReferenceSize.x, availSize.y / ReferenceSize.y);
            s *= refS;
        }
        return std::clamp(s, MinScale, MaxScale);
    }

    UIRenderTransform UIScaleBox::GetEffectiveTransform() const
    {
        const float s = ComputeScaleForSize(GetBounds().Size());
        UIRenderTransform xf = RenderTransform;
        if (std::abs(s - 1.0f) > 1e-4f)
        {
            xf.Pivot = { 0.0f, 0.0f };
            xf.Scale *= s;
        }
        return xf;
    }

    UIVec2 UIScaleBox::ComputeDesiredSize()
    {
        UIVec2 maxChild{ 0.0f, 0.0f };
        for (const auto& child : GetChildren())
        {
            if (!child->IsCollapsed())
                maxChild = glm::max(maxChild, child->Measure());
        }
        return { maxChild.x + Padding.Horizontal(), maxChild.y + Padding.Vertical() };
    }

    void UIScaleBox::ArrangeChildren(const UIRect& contentRect)
    {
        const float s = ComputeScaleForSize(contentRect.Size());
        const UIRect logicalRect{ contentRect.Min, contentRect.Min + contentRect.Size() / s };
        for (const auto& child : GetChildren())
        {
            if (child->IsCollapsed())
                continue;
            child->Arrange(logicalRect);
        }
    }

    void UIScaleBox::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(AutoScale, ReferenceSize, ScaleMultiplier, MinScale, MaxScale);
    }
}

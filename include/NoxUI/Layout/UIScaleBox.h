#pragma once

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // Resolution-independent uniform UI scaler (Unreal DPI ScaleBox / Unity Canvas Scaler / Noesis Viewbox).
    // Scales all descendants uniformly while keeping layout edge-to-edge across any aspect ratio (zero black bars),
    // crisp vector MSDF text, and 1:1 exact hit-testing.
    class UIScaleBox : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIScaleBox)
        explicit UIScaleBox(bool autoScale = true, UIVec2 referenceSize = { 1040.0f, 585.0f }, float scaleMultiplier = 1.0f);

        // When true, computes base scale = min(width / ReferenceSize.x, height / ReferenceSize.y) * ScaleMultiplier.
        // When false, uses ScaleMultiplier directly (e.g. 1.0 = 100%, 1.5 = 150%, 2.0 = 200%).
        bool AutoScale = true;
        UIVec2 ReferenceSize{ 1040.0f, 585.0f };
        float ScaleMultiplier = 1.0f;
        float MinScale = 0.5f;
        float MaxScale = 4.0f;

        float ComputeScaleForSize(const UIVec2& availSize) const;
        float GetActiveScale() const { return ComputeScaleForSize(GetBounds().Size()); }

        UIRenderTransform GetEffectiveTransform() const override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
    };
}

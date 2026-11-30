#pragma once

#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    class UILabel;

    // Horizontal progress bar with SDF rounded track, fill bar, and optional overlay text.
    class UIProgressBar : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIProgressBar)
        explicit UIProgressBar(float fraction = 0.0f, std::string overlayText = {});

        void SetFraction(float fraction);
        float GetFraction() const { return m_Fraction; }

        void SetOverlayText(const std::string& text);
        const std::string& GetOverlayText() const { return m_OverlayText; }

        void SetShowPercentage(bool show);

        bool ShowPercentage = true;
        UIColor FillColor{ 0.24f, 0.56f, 0.96f, 1.0f };
        UIColor FillColorBottom{ 0.16f, 0.42f, 0.85f, 1.0f };
        bool UseCustomFill = false;
        bool UseGradientFill = false;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        void SyncLabel();

        float m_Fraction = 0.0f;
        std::string m_OverlayText;
        Ref<UILabel> m_Label;
    };
}

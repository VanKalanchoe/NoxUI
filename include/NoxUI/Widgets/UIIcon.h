#pragma once

#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // Resolution-independent SDF vector icon widget usable directly in C++ or .nui XML
    // (e.g. <Icon Glyph="Sword" Size="26" Color="#7DD3FC" />).
    // A glyph named "<set>:<icon>" (e.g. "lucide:folder-open") is an SVG icon of a registered icon set (UISvgIcons), drawn in Color /
    // the style's text colour with StrokeWidth (icon units; 0: the file's own).
    class UIIcon : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIIcon)
        explicit UIIcon(std::string glyph = "Star", float size = 20.0f);

        std::string Glyph = "Star";
        float Size = 20.0f;
        UIColor Color{ 0.92f, 0.94f, 0.98f, 1.0f };
        bool UseCustomColor = false;
        UIColor SecondaryColor{ 1.0f, 1.0f, 1.0f, 0.0f };
        bool UseSecondaryColor = false;
        float StrokeWidth = 0.0f;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;
    };
}

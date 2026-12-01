#pragma once

#include <string>
#include <vector>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // Infinitely-scalable SDF vector Path widget supporting standard SVG path data
    // (M/m, L/l, H/h, V/v, C/c, Q/q, Z/z) with ViewBox mapping and resolution-independent GPU strokes.
    class UIPath : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIPath)
        explicit UIPath(std::string data = {}, float size = 24.0f);

        void SetData(const std::string& data);
        const std::string& GetData() const { return m_Data; }

        glm::vec4 ViewBox{ 0.0f, 0.0f, 24.0f, 24.0f }; // (minX, minY, width, height)
        UIColor StrokeColor{ 0.92f, 0.94f, 0.98f, 1.0f };
        bool UseCustomStroke = false;
        float StrokeWidth = 2.0f;
        UIColor FillColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        bool UseFill = false;
        bool EvenOdd = false;
        float Size = 24.0f;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        struct CubicSeg
        {
            UIVec2 P0, P1, P2, P3;
        };
        void ParsePath();

        std::string m_Data;
        std::vector<CubicSeg> m_Segments;
        uint64_t m_FillCacheKey = 0;
        UITextureID m_FillTexture = kInvalidTextureID;
    };
}

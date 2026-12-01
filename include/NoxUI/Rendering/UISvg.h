#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include "NoxUI/Core/UITypes.h"

namespace NoxUI
{
    struct UISvgImage
    {
        uint32_t Width = 0;
        uint32_t Height = 0;
        std::vector<uint8_t> PixelsRGBA8;
    };

    // Zero-dependency C++20 SVG parser + 4x supersampled anti-aliased scanline rasterizer.
    // Supports <svg viewBox>, <g transform>, <path d="M/L/H/V/C/S/Q/T/A/Z">, <polygon>,
    // <polyline>, <rect>, <circle>, <ellipse>, <line>, fill/stroke/opacity/fill-rule and inline style="...".
    class UISvg
    {
    public:
        static bool RasterizeString(std::string_view svgXml, uint32_t maxDim, UISvgImage& out);
        static bool RasterizeFile(const std::filesystem::path& path, uint32_t maxDim, UISvgImage& out);
        static bool RasterizePathData(std::string_view pathD, const glm::vec4& viewBox,
                                      const UIColor& fillColor, const UIColor& strokeColor,
                                      float strokeWidth, uint32_t targetW, uint32_t targetH,
                                      UISvgImage& out, bool evenOdd = false);
    };
}

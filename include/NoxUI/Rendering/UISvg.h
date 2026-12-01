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

    // Vector graphics & SVG rasterizer.
    // Powered by ThorVG (MIT) when NOXUI_HAS_THORVG=1 (full SVG 1.1/2.0: gradients, masks, clipPaths,
    // <defs>, <use>, strokes, dashes, Illustrator/Figma art) with a built-in fallback rasterizer.
    class UISvg
    {
    public:
        static bool IsThorVGEnabled();
        static bool EnsureThorVGInitialized();
        static bool RasterizeString(std::string_view svgXml, uint32_t maxDim, UISvgImage& out);
        static bool RasterizeFile(const std::filesystem::path& path, uint32_t maxDim, UISvgImage& out);
        static bool RasterizePathData(std::string_view pathD, const glm::vec4& viewBox,
                                      const UIColor& fillColor, const UIColor& strokeColor,
                                      float strokeWidth, uint32_t targetW, uint32_t targetH,
                                      UISvgImage& out, bool evenOdd = false);
    };
}

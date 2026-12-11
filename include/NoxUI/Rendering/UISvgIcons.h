#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

#include <glm/glm.hpp>

#include "NoxUI/Core/UITypes.h"

namespace NoxUI
{
    class UIDrawList;

    // Line icons from SVG files (Lucide and other 24x24 stroke sets), drawn at the size they are shown and in any colour.
    //
    // An icon set is a folder of .svg files registered under a name; an icon is named "<set>:<file name without .svg>", e.g.
    // "lucide:folder-open". Each icon is rasterized by UISvg once per pixel size (white, its edges anti-aliased), uploaded as a texture
    // with UIImage's uploader, and drawn as a quad tinted with the colour asked for -- changing colour costs nothing. The stroke width
    // (the files' stroke-width, in the icon's own 24-unit grid) can be set per draw: a new width re-rasterizes into the same texture.
    //
    // The pixel size is the drawn size times the draw list's raster scale (UIDrawList::GetRasterScale, set by UIContext while it
    // scales the whole UI), so icons stay sharp at any UI scale. Main thread only (like the glyph cache).
    class UISvgIcons
    {
    public:
        static UISvgIcons& Get();

        // Registers (or replaces) a folder of .svg files as an icon set. False: the folder does not exist.
        bool AddIconSet(const std::string& setName, const std::filesystem::path& folder);
        // Whether "<set>:<icon>" names an icon file of a registered set.
        bool Has(std::string_view iconName) const;

        struct Image
        {
            UITextureID Texture = kInvalidTextureID;
            uint32_t Width = 0;  // pixels
            uint32_t Height = 0;
        };
        // The icon rasterized at `pixelSize` pixels with `strokeWidth` (icon units; <= 0: the file's own). Rasterized and uploaded now
        // when new. Null: no such icon, the file cannot be read or drawn, or no texture uploader is set (UIImage::SetTextureUploader).
        const Image* Find(std::string_view iconName, uint32_t pixelSize, float strokeWidth = 0.0f);

        // Draws the icon centred in [min, max] (square, the smaller side), tinted `color`. False when it could not be drawn.
        bool Draw(UIDrawList& drawList, std::string_view iconName, const glm::vec2& min, const glm::vec2& max, const glm::vec4& color,
                  float strokeWidth = 0.0f);

        // The SVG text with every "currentColor" turned white and the stroke width replaced (strokeWidth > 0): what is rasterized.
        // (Public for tests.)
        static std::string PrepareSvg(std::string svg, float strokeWidth);

        // Forgets the rasterized icons (their textures stay with the backend; call when the backend is recreated).
        void ClearImages();

    private:
        UISvgIcons() = default;

        struct Entry
        {
            Image Img;
            float StrokeWidth = 0.0f;
            bool Failed = false;
        };
        std::filesystem::path FileOf(std::string_view iconName) const;

        std::unordered_map<std::string, std::filesystem::path> m_Sets;
        std::unordered_map<std::string, std::string> m_Sources;  // icon name -> SVG text (read once)
        std::unordered_map<std::string, Entry> m_Images;          // "<icon>@<pixels>" -> its texture
    };
}

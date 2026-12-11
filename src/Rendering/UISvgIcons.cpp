#include "NoxUI/Rendering/UISvgIcons.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
#include <system_error>

#include "NoxUI/Core/UILog.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UISvg.h"
#include "NoxUI/Widgets/UIImage.h"

namespace NoxUI
{
    UISvgIcons& UISvgIcons::Get()
    {
        static UISvgIcons s_Instance;
        return s_Instance;
    }

    bool UISvgIcons::AddIconSet(const std::string& setName, const std::filesystem::path& folder)
    {
        std::error_code ec;
        if (setName.empty() || !std::filesystem::is_directory(folder, ec))
        {
            LogMessage(LogLevel::Warn, "UISvgIcons: no icon folder '" + folder.string() + "' for the set '" + setName + "'");
            return false;
        }
        m_Sets[setName] = folder;
        // Icons of the set read or drawn before come from the new folder now.
        const std::string prefix = setName + ":";
        std::erase_if(m_Sources, [&](const auto& kv) { return kv.first.starts_with(prefix); });
        std::erase_if(m_Images, [&](const auto& kv) { return kv.first.starts_with(prefix); });
        return true;
    }

    std::filesystem::path UISvgIcons::FileOf(std::string_view iconName) const
    {
        const size_t colon = iconName.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon + 1 >= iconName.size())
            return {};
        const auto set = m_Sets.find(std::string(iconName.substr(0, colon)));
        if (set == m_Sets.end())
            return {};
        const std::string_view icon = iconName.substr(colon + 1);
        // A plain file name: no folders, no way out of the set's folder.
        if (icon.find_first_of("/\\") != std::string_view::npos || icon.find("..") != std::string_view::npos)
            return {};
        return set->second / (std::string(icon) + ".svg");
    }

    bool UISvgIcons::Has(std::string_view iconName) const
    {
        if (m_Sources.contains(std::string(iconName)))
            return true;
        const std::filesystem::path file = FileOf(iconName);
        std::error_code ec;
        return !file.empty() && std::filesystem::is_regular_file(file, ec);
    }

    std::string UISvgIcons::PrepareSvg(std::string svg, float strokeWidth)
    {
        for (size_t at = svg.find("currentColor"); at != std::string::npos; at = svg.find("currentColor", at + 7))
            svg.replace(at, 12, "#ffffff");
        if (strokeWidth > 0.0f)
        {
            char value[32];
            std::snprintf(value, sizeof(value), "%g", static_cast<double>(strokeWidth));
            // Every stroke-width="..." attribute (the root's in Lucide; elements that set their own keep the same width).
            const std::string key = "stroke-width=\"";
            for (size_t at = svg.find(key); at != std::string::npos; at = svg.find(key, at + 1))
            {
                const size_t start = at + key.size();
                const size_t end = svg.find('"', start);
                if (end == std::string::npos)
                    break;
                svg.replace(start, end - start, value);
            }
        }
        return svg;
    }

    const UISvgIcons::Image* UISvgIcons::Find(std::string_view iconName, uint32_t pixelSize, float strokeWidth)
    {
        if (pixelSize == 0 || pixelSize > 1024)
            return nullptr;
        const std::string name(iconName);
        const std::string key = name + "@" + std::to_string(pixelSize);
        Entry& entry = m_Images[key];
        if (entry.Failed)
            return nullptr;
        if (entry.Img.Texture != kInvalidTextureID && entry.StrokeWidth == strokeWidth)
            return &entry.Img;

        auto source = m_Sources.find(name);
        if (source == m_Sources.end())
        {
            const std::filesystem::path file = FileOf(iconName);
            std::ifstream in(file, std::ios::binary);
            if (file.empty() || !in)
            {
                entry.Failed = true;
                LogMessage(LogLevel::Warn, "UISvgIcons: no icon '" + name + "'");
                return nullptr;
            }
            std::ostringstream text;
            text << in.rdbuf();
            source = m_Sources.emplace(name, text.str()).first;
        }

        UISvgImage raster;
        if (!UISvg::RasterizeString(PrepareSvg(source->second, strokeWidth), pixelSize, raster) || raster.PixelsRGBA8.empty())
        {
            entry.Failed = true;
            LogMessage(LogLevel::Warn, "UISvgIcons: could not draw the icon '" + name + "'");
            return nullptr;
        }

        // A new stroke width at the same size: the same texture, new pixels.
        if (entry.Img.Texture != kInvalidTextureID && entry.Img.Width == raster.Width && entry.Img.Height == raster.Height &&
            UIImage::UpdateTextureRGBA8(entry.Img.Texture, raster.Width, raster.Height, raster.PixelsRGBA8.data()))
        {
            entry.StrokeWidth = strokeWidth;
            return &entry.Img;
        }
        const UITextureID texture = UIImage::UploadTextureRGBA8(raster.Width, raster.Height, raster.PixelsRGBA8.data(), false);
        if (texture == kInvalidTextureID)
            return nullptr; // (no uploader yet: try again next time, do not mark it failed)
        entry.Img = { texture, raster.Width, raster.Height };
        entry.StrokeWidth = strokeWidth;
        return &entry.Img;
    }

    bool UISvgIcons::Draw(UIDrawList& drawList, std::string_view iconName, const glm::vec2& min, const glm::vec2& max,
                          const glm::vec4& color, float strokeWidth)
    {
        const float side = std::min(max.x - min.x, max.y - min.y);
        if (side <= 0.5f || color.a <= 0.0f)
            return false;
        const float rasterScale = std::max(drawList.GetRasterScale(), 0.01f);
        // Whole device pixels, placed on whole device pixels: the texture maps texel for pixel.
        const uint32_t pixels = static_cast<uint32_t>(std::max(1.0f, std::round(side * rasterScale)));
        const float drawn = static_cast<float>(pixels) / rasterScale;
        const glm::vec2 centre = (min + max) * 0.5f;
        glm::vec2 topLeft = centre - glm::vec2(drawn * 0.5f);
        topLeft = glm::round(topLeft * rasterScale) / rasterScale;
        UITextureID texture = kInvalidTextureID;
        if (drawList.IsFingerprintOnly())
        {
            // A list nobody draws (UIElement::HashPaintOutput): record which icon goes where without rasterizing anything.
            char stroke[32];
            std::snprintf(stroke, sizeof(stroke), "@%u/%g", pixels, static_cast<double>(strokeWidth));
            texture = static_cast<UITextureID>(std::hash<std::string>{}(std::string(iconName) + stroke)) & ~(1ull << 63);
        }
        else
        {
            const Image* image = Find(iconName, pixels, strokeWidth);
            if (!image)
                return false;
            texture = image->Texture;
        }
        drawList.AddTexturedQuad(topLeft, topLeft + glm::vec2(drawn), texture, { 0.0f, 0.0f }, { 1.0f, 1.0f }, color);
        return true;
    }

    void UISvgIcons::ClearImages()
    {
        m_Images.clear();
    }
}

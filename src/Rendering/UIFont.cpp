#include "NoxUI/Rendering/UIFont.h"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <string>

#include "NoxUI/Core/UILog.h"
#include "Rendering/UIMSDFData.h"

namespace NoxUI
{
    namespace
    {
        constexpr uint32_t kMsdfCacheMagic = 0x4644534Du; // "MSDF"
        constexpr uint32_t kMsdfCacheVersion = 2u;

        uint64_t HashBytes(const uint8_t* data, size_t size)
        {
            uint64_t h = 14695981039346656037ULL;
            for (size_t i = 0; i < size; ++i)
            {
                h ^= data[i];
                h *= 1099511628211ULL;
            }
            return h;
        }

        struct MsdfCacheHeader
        {
            uint32_t Magic = kMsdfCacheMagic;
            uint32_t Version = kMsdfCacheVersion;
            uint64_t FontHash = 0;
            uint64_t FontSize = 0;
            uint32_t Width = 0;
            uint32_t Height = 0;
            uint32_t GlyphCount = 0;
        };

        std::filesystem::path CacheFileFor(const std::filesystem::path& cacheDir, const std::string& name, uint64_t fontHash)
        {
            std::string stem = std::filesystem::path(name).stem().string();
            for (char& c : stem)
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
                    c = '_';
            char suffix[24];
            std::snprintf(suffix, sizeof(suffix), "_%016llx.msdf", static_cast<unsigned long long>(fontHash));
            return cacheDir / (stem + suffix);
        }

        template <typename T, typename S, int N, msdf_atlas::GeneratorFunction<S, N> GenFunc>
        void GenerateMSDFAtlasRGBA8(
            const std::vector<msdf_atlas::GlyphGeometry>& glyphs,
            uint32_t width,
            uint32_t height,
            std::vector<uint8_t>& outPixels)
        {
            msdf_atlas::GeneratorAttributes attributes;
            attributes.config.overlapSupport = true;
            attributes.scanlinePass = true;

            msdf_atlas::ImmediateAtlasGenerator<S, N, GenFunc, msdf_atlas::BitmapAtlasStorage<T, N>> generator(
                static_cast<int>(width), static_cast<int>(height));
            generator.setAttributes(attributes);
            generator.setThreadCount(8);
            generator.generate(glyphs.data(), static_cast<int>(glyphs.size()));

            const msdfgen::BitmapConstRef<T, N> bitmap =
                static_cast<msdfgen::BitmapConstRef<T, N>>(generator.atlasStorage());

            const size_t pixelCount = static_cast<size_t>(bitmap.width) * static_cast<size_t>(bitmap.height);
            outPixels.resize(pixelCount * 4u);
            const uint8_t* src = reinterpret_cast<const uint8_t*>(bitmap.pixels);
            for (size_t i = 0; i < pixelCount; ++i)
            {
                outPixels[i * 4u + 0u] = src[i * 3u + 0u];
                outPixels[i * 4u + 1u] = src[i * 3u + 1u];
                outPixels[i * 4u + 2u] = src[i * 3u + 2u];
                outPixels[i * 4u + 3u] = 255u;
            }
        }
    }

    UIFont::UIFont(const std::filesystem::path& fontPath)
        : m_Data(std::make_unique<UIMSDFData>())
    {
        std::ifstream file(fontPath, std::ios::binary | std::ios::ate);
        if (!file.is_open())
        {
            LogMessage(LogLevel::Error, "UIFont: Failed to open font '" + fontPath.string() + "'");
            return;
        }

        const std::streamsize size = file.tellg();
        if (size <= 0)
        {
            LogMessage(LogLevel::Error, "UIFont: Font file is empty '" + fontPath.string() + "'");
            return;
        }
        file.seekg(0, std::ios::beg);

        std::vector<uint8_t> fontData(static_cast<size_t>(size));
        if (!file.read(reinterpret_cast<char*>(fontData.data()), size))
        {
            LogMessage(LogLevel::Error, "UIFont: Failed to read font '" + fontPath.string() + "'");
            return;
        }

        Load(fontData, fontPath.string());
    }

    UIFont::UIFont(const std::vector<uint8_t>& fontData, const std::string& name)
        : m_Data(std::make_unique<UIMSDFData>())
    {
        Load(fontData, name);
    }

    UIFont::~UIFont() = default;

    void UIFont::Load(const std::vector<uint8_t>& fontData, const std::string& name)
    {
        static std::atomic<uint64_t> s_NextCacheId{ 1 };
        m_CacheId = s_NextCacheId.fetch_add(1);
        m_Name = name;
        m_FontBytes = fontData;
        msdfgen::FreetypeHandle* ft = msdfgen::initializeFreetype();
        if (!ft)
        {
            LogMessage(LogLevel::Error, "UIFont: Failed to open FreeType");
            return;
        }

        msdfgen::FontHandle* font = fontData.empty() ? nullptr
            : msdfgen::loadFontData(ft, reinterpret_cast<const msdfgen::byte*>(fontData.data()), static_cast<int>(fontData.size()));
        if (!font)
        {
            LogMessage(LogLevel::Error, "UIFont: Failed to load font '" + name + "'");
            msdfgen::deinitializeFreetype(ft);
            return;
        }

        struct CharsetRange
        {
            uint32_t Begin, End;
        };

        // Global-ready MSDF charset: Basic Latin + Latin Supplement + typography punctuation (bullets, dashes, arrows, symbols)
        static constexpr CharsetRange kCharsetRanges[] = {
            { 0x0020u, 0x00FFu },
            { 0x2013u, 0x203Au }, // en/em-dash, quotes, bullet, ellipsis, per mille, primes, single angle quotes (the "›" of a breadcrumb)
            { 0x2190u, 0x2193u }, // directional arrows
            { 0x25A0u, 0x25CFu }, // geometric markers (diamonds, circles)
            { 0x2605u, 0x2606u }  // stars
        };

        msdf_atlas::Charset charset;
        for (const CharsetRange& range : kCharsetRanges)
        {
            for (uint32_t c = range.Begin; c <= range.End; ++c)
                charset.add(c);
        }

        constexpr double fontScale = 1.0;
        m_Data->FontGeometry = msdf_atlas::FontGeometry(&m_Data->Glyphs);
        const int glyphsLoaded = m_Data->FontGeometry.loadCharset(font, fontScale, charset);
        LogMessage(LogLevel::Info, "UIFont: Loaded " + std::to_string(glyphsLoaded) + " glyphs from '" + name + "'");

        double emSize = 48.0;
        msdf_atlas::TightAtlasPacker atlasPacker;
        atlasPacker.setPixelRange(4.0);
        atlasPacker.setMiterLimit(1.0);
        atlasPacker.setScale(emSize);
        const int remaining = atlasPacker.pack(m_Data->Glyphs.data(), static_cast<int>(m_Data->Glyphs.size()));
        if (remaining != 0)
        {
            LogMessage(LogLevel::Error, "UIFont: Failed to pack all glyphs into atlas (" + std::to_string(remaining) + " remaining)");
            msdfgen::destroyFont(font);
            msdfgen::deinitializeFreetype(ft);
            return;
        }

        int width = 0;
        int height = 0;
        atlasPacker.getDimensions(width, height);
        m_AtlasWidth = static_cast<uint32_t>(std::max(1, width));
        m_AtlasHeight = static_cast<uint32_t>(std::max(1, height));

        bool loadedFromCache = false;
        std::filesystem::path cachePath;
        uint64_t fontHash = 0;
        if (!s_CacheDirectory.empty())
        {
            fontHash = HashBytes(fontData.data(), fontData.size());
            cachePath = CacheFileFor(s_CacheDirectory, name, fontHash);
            std::ifstream in(cachePath, std::ios::binary);
            MsdfCacheHeader hdr{};
            if (in && in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr)) &&
                hdr.Magic == kMsdfCacheMagic && hdr.Version == kMsdfCacheVersion &&
                hdr.FontHash == fontHash && hdr.FontSize == static_cast<uint64_t>(fontData.size()) &&
                hdr.Width == m_AtlasWidth && hdr.Height == m_AtlasHeight &&
                hdr.GlyphCount == static_cast<uint32_t>(m_Data->Glyphs.size()))
            {
                const size_t byteCount = static_cast<size_t>(m_AtlasWidth) * static_cast<size_t>(m_AtlasHeight) * 4u;
                m_AtlasPixels.resize(byteCount);
                if (in.read(reinterpret_cast<char*>(m_AtlasPixels.data()), static_cast<std::streamsize>(byteCount)))
                    loadedFromCache = true;
            }
        }

        if (!loadedFromCache)
        {
            constexpr float kDefaultAngleThreshold = 3.0f;
            constexpr uint64_t kLcgMultiplier = 6364136223846793005ULL;
            uint64_t glyphSeed = 0;
            for (msdf_atlas::GlyphGeometry& glyph : m_Data->Glyphs)
            {
                glyphSeed *= kLcgMultiplier;
                glyph.edgeColoring(msdfgen::edgeColoringInkTrap, kDefaultAngleThreshold, glyphSeed);
            }

            GenerateMSDFAtlasRGBA8<uint8_t, float, 3, msdf_atlas::msdfGenerator>(
                m_Data->Glyphs, m_AtlasWidth, m_AtlasHeight, m_AtlasPixels);

            if (!cachePath.empty() && !m_AtlasPixels.empty())
            {
                std::error_code ec;
                std::filesystem::create_directories(s_CacheDirectory, ec);
                std::ofstream out(cachePath, std::ios::binary | std::ios::trunc);
                if (out)
                {
                    MsdfCacheHeader hdr{};
                    hdr.FontHash = fontHash;
                    hdr.FontSize = static_cast<uint64_t>(fontData.size());
                    hdr.Width = m_AtlasWidth;
                    hdr.Height = m_AtlasHeight;
                    hdr.GlyphCount = static_cast<uint32_t>(m_Data->Glyphs.size());
                    out.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
                    out.write(reinterpret_cast<const char*>(m_AtlasPixels.data()), static_cast<std::streamsize>(m_AtlasPixels.size()));
                }
            }
        }
        m_Data->BuildByteGlyphs();

        if (s_UploadCallback)
            m_AtlasTextureId = s_UploadCallback(m_AtlasWidth, m_AtlasHeight, m_AtlasPixels.data());

        msdfgen::destroyFont(font);
        msdfgen::deinitializeFreetype(ft);
    }

    void UIFont::SetDefaultFontPath(const std::filesystem::path& path)
    {
        s_DefaultFontPath = path;
    }

    const std::filesystem::path& UIFont::GetDefaultFontPath()
    {
        return s_DefaultFontPath;
    }

    void UIFont::SetDefault(const Ref<UIFont>& font)
    {
        s_DefaultFont = font;
    }

    Ref<UIFont> UIFont::GetDefault()
    {
        if (!s_DefaultFont && !s_DefaultFontPath.empty() && std::filesystem::exists(s_DefaultFontPath))
            s_DefaultFont = CreateRef<UIFont>(s_DefaultFontPath);
        return s_DefaultFont;
    }

    void UIFont::ReleaseDefault()
    {
        s_DefaultFont = nullptr;
        s_FontCache.clear();
    }

    void UIFont::RegisterFontPath(std::string name, const std::filesystem::path& path)
    {
        if (name.empty() || path.empty())
            return;
        s_FontPaths[std::move(name)] = path;
    }

    void UIFont::RegisterFont(std::string name, const Ref<UIFont>& font)
    {
        if (name.empty() || !font)
            return;
        s_FontCache[std::move(name)] = font;
    }

    Ref<UIFont> UIFont::GetFont(std::string_view nameOrPath)
    {
        if (nameOrPath.empty() || nameOrPath == "Default" || nameOrPath == "Regular")
            return GetDefault();

        const std::string key(nameOrPath);
        if (auto it = s_FontCache.find(key); it != s_FontCache.end())
            return it->second;

        std::filesystem::path resolved;
        if (auto pit = s_FontPaths.find(key); pit != s_FontPaths.end())
            resolved = pit->second;
        else
            resolved = std::filesystem::path(key);

        std::error_code ec;
        if (!resolved.empty() && !std::filesystem::exists(resolved, ec) && s_PathResolver)
            resolved = s_PathResolver(resolved);
        if (!resolved.empty() && !std::filesystem::exists(resolved, ec))
        {
            std::filesystem::path dir = std::filesystem::current_path(ec);
            for (int depth = 0; depth < 5 && !dir.empty(); ++depth)
            {
                auto cand = dir / resolved;
                if (std::filesystem::exists(cand, ec)) { resolved = cand; break; }
                auto parent = dir.parent_path();
                if (parent == dir) break;
                dir = parent;
            }
        }
        if (!resolved.empty() && std::filesystem::exists(resolved, ec))
        {
            Ref<UIFont> loaded = CreateRef<UIFont>(resolved);
            if (loaded && loaded->IsValid())
            {
                s_FontCache[key] = loaded;
                return loaded;
            }
        }
        else if (std::vector<uint8_t> bytes; s_BytesLoader && !s_MissingFonts.contains(key) && s_BytesLoader(key, bytes) && !bytes.empty())
        {
            Ref<UIFont> loaded = CreateRef<UIFont>(bytes, key);
            if (loaded->IsValid())
            {
                s_FontCache[key] = loaded;
                return loaded;
            }
        }
        if (s_MissingFonts.insert(key).second)
            LogMessage(LogLevel::Warn, "UIFont: no font '" + key + "'; the default font is used");
        return GetDefault();
    }

    std::vector<std::string> UIFont::GetRegisteredFontNames()
    {
        std::vector<std::string> out;
        out.push_back("Regular");
        for (const auto& [k, _] : s_FontPaths)
            if (std::find(out.begin(), out.end(), k) == out.end())
                out.push_back(k);
        for (const auto& [k, _] : s_FontCache)
            if (std::find(out.begin(), out.end(), k) == out.end())
                out.push_back(k);
        std::sort(out.begin(), out.end());
        return out;
    }

    void UIFont::ReleaseAll()
    {
        s_DefaultFont = nullptr;
        s_FontCache.clear();
        s_MissingFonts.clear();
    }

    void UIFont::SetAtlasUploadCallback(AtlasUploadCallback callback)
    {
        s_UploadCallback = std::move(callback);
        if (s_UploadCallback)
        {
            auto uploadIfNeeded = [&](const Ref<UIFont>& f)
            {
                if (f && f->IsValid() && f->GetAtlasTextureID() == kInvalidTextureID)
                {
                    f->SetAtlasTextureID(s_UploadCallback(
                        f->GetAtlasWidth(),
                        f->GetAtlasHeight(),
                        f->GetAtlasPixelsRGBA8().data()));
                }
            };
            uploadIfNeeded(s_DefaultFont);
            for (auto& [_, f] : s_FontCache)
                uploadIfNeeded(f);
        }
    }
}

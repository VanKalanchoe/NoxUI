#include "NoxUI/Core/UIDocument.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include <yaml-cpp/yaml.h>

#include "NoxUI/Core/UIMarkup.h"

namespace NoxUI
{
    namespace
    {
        constexpr uint32_t kNuidMagic      = 0x4449554Eu; // "NUID" little-endian (UIDocument v2 bundle)
        constexpr uint32_t kNuibTreeMagic  = 0x4249554Eu; // "NUIB" little-endian (UIMarkup binary tree)
        constexpr uint32_t kNuidVersion    = 2u;
        constexpr uint32_t kChunkTree      = 0x45455254u; // "TREE"
        constexpr uint32_t kChunkAnim      = 0x4D494E41u; // "ANIM"
        constexpr uint32_t kChunkCss       = 0x53534353u; // "SCSS"
        constexpr uint32_t kChunkData      = 0x41544144u; // "DATA"

        void BinWriteU32(std::vector<uint8_t>& out, uint32_t v)
        {
            const size_t pos = out.size();
            out.resize(pos + 4);
            std::memcpy(out.data() + pos, &v, 4);
        }

        void BinWriteF32(std::vector<uint8_t>& out, float v)
        {
            const size_t pos = out.size();
            out.resize(pos + 4);
            std::memcpy(out.data() + pos, &v, 4);
        }

        void BinWriteU8(std::vector<uint8_t>& out, uint8_t v)
        {
            out.push_back(v);
        }

        void BinWriteString(std::vector<uint8_t>& out, std::string_view s)
        {
            BinWriteU32(out, static_cast<uint32_t>(s.size()));
            out.insert(out.end(), s.begin(), s.end());
        }

        void BinWriteChunk(std::vector<uint8_t>& out, uint32_t tag, const uint8_t* data, size_t size)
        {
            BinWriteU32(out, tag);
            BinWriteU32(out, static_cast<uint32_t>(size));
            if (size > 0 && data)
                out.insert(out.end(), data, data + size);
        }

        bool BinReadU32(const uint8_t* data, size_t size, size_t& cursor, uint32_t& out)
        {
            if (cursor + 4 > size)
                return false;
            std::memcpy(&out, data + cursor, 4);
            cursor += 4;
            return true;
        }

        bool BinReadF32(const uint8_t* data, size_t size, size_t& cursor, float& out)
        {
            if (cursor + 4 > size)
                return false;
            std::memcpy(&out, data + cursor, 4);
            cursor += 4;
            return true;
        }

        bool BinReadU8(const uint8_t* data, size_t size, size_t& cursor, uint8_t& out)
        {
            if (cursor + 1 > size)
                return false;
            out = data[cursor++];
            return true;
        }

        bool BinReadString(const uint8_t* data, size_t size, size_t& cursor, std::string& out)
        {
            uint32_t len = 0;
            if (!BinReadU32(data, size, cursor, len) || cursor + len > size)
                return false;
            out.assign(reinterpret_cast<const char*>(data + cursor), len);
            cursor += len;
            return true;
        }

        void WriteStoryboardBin(std::vector<uint8_t>& out, const UIStoryboard& sb)
        {
            BinWriteString(out, sb.Name);
            BinWriteF32(out, sb.Duration);
            BinWriteU8(out, sb.Loop ? 1u : 0u);
            BinWriteU8(out, sb.AutoReverse ? 1u : 0u);
            BinWriteU32(out, static_cast<uint32_t>(sb.Tracks.size()));
            for (const UIAnimationTrack& tr : sb.Tracks)
            {
                BinWriteString(out, tr.TargetName);
                BinWriteU32(out, static_cast<uint32_t>(tr.Property));
                BinWriteU32(out, static_cast<uint32_t>(tr.Keyframes.size()));
                for (const UIKeyframe& kf : tr.Keyframes)
                {
                    BinWriteF32(out, kf.Time);
                    BinWriteF32(out, kf.Value);
                    BinWriteU32(out, static_cast<uint32_t>(kf.Easing));
                }
            }
        }

        bool ReadStoryboardBin(const uint8_t* data, size_t size, size_t& cursor, UIStoryboard& sb)
        {
            uint8_t loop = 0, autoRev = 0;
            uint32_t trackCount = 0;
            if (!BinReadString(data, size, cursor, sb.Name) ||
                !BinReadF32(data, size, cursor, sb.Duration) ||
                !BinReadU8(data, size, cursor, loop) ||
                !BinReadU8(data, size, cursor, autoRev) ||
                !BinReadU32(data, size, cursor, trackCount))
                return false;
            sb.Duration = std::max(0.1f, sb.Duration);
            sb.Loop = loop != 0;
            sb.AutoReverse = autoRev != 0;
            sb.Playing = false;
            sb.CurrentTime = 0.0f;
            sb.Reversing = false;
            sb.Tracks.clear();
            sb.Tracks.reserve(trackCount);
            for (uint32_t t = 0; t < trackCount; ++t)
            {
                UIAnimationTrack tr;
                uint32_t propEnum = 0, kfCount = 0;
                if (!BinReadString(data, size, cursor, tr.TargetName) ||
                    !BinReadU32(data, size, cursor, propEnum) ||
                    !BinReadU32(data, size, cursor, kfCount))
                    return false;
                tr.Property = static_cast<UIAnimProp>(propEnum);
                for (uint32_t k = 0; k < kfCount; ++k)
                {
                    float tm = 0.0f, val = 0.0f;
                    uint32_t easeEnum = 0;
                    if (!BinReadF32(data, size, cursor, tm) ||
                        !BinReadF32(data, size, cursor, val) ||
                        !BinReadU32(data, size, cursor, easeEnum))
                        return false;
                    tr.SetKeyframe(tm, val, static_cast<UIEasing>(easeEnum));
                }
                sb.Tracks.push_back(std::move(tr));
            }
            return true;
        }

        void WriteDataContextBin(std::vector<uint8_t>& out, const UIDataContext& ctx)
        {
            const auto& vals = ctx.GetValues();
            BinWriteU32(out, static_cast<uint32_t>(vals.size()));
            for (const auto& [k, v] : vals)
            {
                BinWriteString(out, k);
                BinWriteString(out, v);
            }
            const auto& items = ctx.GetAllItems();
            BinWriteU32(out, static_cast<uint32_t>(items.size()));
            for (const auto& [listKey, rows] : items)
            {
                BinWriteString(out, listKey);
                BinWriteU32(out, static_cast<uint32_t>(rows.size()));
                for (const auto& row : rows)
                {
                    BinWriteU32(out, static_cast<uint32_t>(row.size()));
                    for (const auto& [rk, rv] : row)
                    {
                        BinWriteString(out, rk);
                        BinWriteString(out, rv);
                    }
                }
            }
        }

        bool ReadDataContextBin(const uint8_t* data, size_t size, size_t& cursor, UIDataContext& ctx)
        {
            uint32_t scalarCount = 0;
            if (!BinReadU32(data, size, cursor, scalarCount))
                return false;
            for (uint32_t i = 0; i < scalarCount; ++i)
            {
                std::string k, v;
                if (!BinReadString(data, size, cursor, k) || !BinReadString(data, size, cursor, v))
                    return false;
                ctx.Set(k, std::move(v));
            }
            uint32_t listCount = 0;
            if (!BinReadU32(data, size, cursor, listCount))
                return false;
            for (uint32_t i = 0; i < listCount; ++i)
            {
                std::string listKey;
                uint32_t rowCount = 0;
                if (!BinReadString(data, size, cursor, listKey) || !BinReadU32(data, size, cursor, rowCount))
                    return false;
                std::vector<UIDataContext::DataRow> rows;
                rows.reserve(rowCount);
                for (uint32_t r = 0; r < rowCount; ++r)
                {
                    uint32_t colCount = 0;
                    if (!BinReadU32(data, size, cursor, colCount))
                        return false;
                    UIDataContext::DataRow row;
                    for (uint32_t c = 0; c < colCount; ++c)
                    {
                        std::string rk, rv;
                        if (!BinReadString(data, size, cursor, rk) || !BinReadString(data, size, cursor, rv))
                            return false;
                        row[std::move(rk)] = std::move(rv);
                    }
                    rows.push_back(std::move(row));
                }
                ctx.SetItems(listKey, std::move(rows));
            }
            return true;
        }

        bool ReadBinaryFile(const std::filesystem::path& p, std::vector<uint8_t>& out)
        {
            std::ifstream in(p, std::ios::binary | std::ios::ate);
            if (!in)
                return false;
            const std::streamoff sz = in.tellg();
            if (sz < 0)
                return false;
            out.resize(static_cast<size_t>(sz));
            in.seekg(0, std::ios::beg);
            if (sz > 0)
                in.read(reinterpret_cast<char*>(out.data()), sz);
            return static_cast<bool>(in);
        }

        constexpr UIAnimProp kAllProps[] = { UIAnimProp::Opacity, UIAnimProp::TranslateX, UIAnimProp::TranslateY,
                                             UIAnimProp::ScaleX, UIAnimProp::ScaleY, UIAnimProp::Width, UIAnimProp::Height,
                                             UIAnimProp::Rotation };
        constexpr UIEasing kAllEasings[] = { UIEasing::Linear, UIEasing::EaseInQuad, UIEasing::EaseOutQuad, UIEasing::EaseInOutQuad,
                                             UIEasing::EaseInCubic, UIEasing::EaseOutCubic, UIEasing::EaseInOutCubic, UIEasing::EaseOutBack,
                                             UIEasing::EaseOutExpo, UIEasing::EaseInOutBounce };

        std::string FormatNum(float v)
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.4g", static_cast<double>(v));
            return buf;
        }

        std::string EscapeJson(std::string_view s)
        {
            std::string out;
            for (char c : s)
            {
                if (c == '"' || c == '\\') out.push_back('\\');
                out.push_back(c);
            }
            return out;
        }

        bool ReadTextFile(const std::filesystem::path& p, std::string& out)
        {
            std::ifstream in(p, std::ios::binary);
            if (!in)
                return false;
            std::ostringstream ss;
            ss << in.rdbuf();
            out = ss.str();
            return true;
        }

        bool WriteTextFile(const std::filesystem::path& p, std::string_view text)
        {
            std::ofstream out(p, std::ios::binary | std::ios::trunc);
            if (!out)
                return false;
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            return static_cast<bool>(out);
        }

        std::filesystem::path WithSuffix(const std::filesystem::path& nuiPath, const char* suffix)
        {
            std::filesystem::path p = nuiPath;
            p.replace_extension();
            p += suffix;
            return p;
        }
    }

    void ApplyAnimationValue(UIElement& el, UIAnimProp prop, float val)
    {
        switch (prop)
        {
        case UIAnimProp::Opacity:    el.Opacity = std::clamp(val, 0.0f, 1.0f); break;
        case UIAnimProp::TranslateX: el.RenderTransform.Translate.x = val; break;
        case UIAnimProp::TranslateY: el.RenderTransform.Translate.y = val; break;
        case UIAnimProp::ScaleX:     el.RenderTransform.Scale.x = std::max(0.01f, val); break;
        case UIAnimProp::ScaleY:     el.RenderTransform.Scale.y = std::max(0.01f, val); break;
        case UIAnimProp::Width:      el.WidthMode = UISizeMode::Fixed; el.FixedSize.x = std::max(4.0f, val); break;
        case UIAnimProp::Height:     el.HeightMode = UISizeMode::Fixed; el.FixedSize.y = std::max(4.0f, val); break;
        case UIAnimProp::Rotation:   el.RenderTransform.Rotation = val; break;
        }
    }

    bool ParseAnimProp(std::string_view name, UIAnimProp& out)
    {
        for (UIAnimProp p : kAllProps)
            if (name == UIAnimPropName(p)) { out = p; return true; }
        return false;
    }

    const char* EasingName(UIEasing e)
    {
        return UIEasingName(e);
    }

    bool ParseEasing(std::string_view name, UIEasing& out)
    {
        for (UIEasing e : kAllEasings)
            if (name == EasingName(e)) { out = e; return true; }
        return false;
    }

    std::string SaveStoryboardJson(const UIStoryboard& sb)
    {
        std::string out = "{\n";
        out += "  \"Name\": \"" + EscapeJson(sb.Name) + "\",\n";
        out += "  \"Duration\": " + FormatNum(sb.Duration) + ",\n";
        out += std::string("  \"Loop\": ") + (sb.Loop ? "true" : "false") + ",\n";
        out += std::string("  \"AutoReverse\": ") + (sb.AutoReverse ? "true" : "false") + ",\n";
        out += "  \"Tracks\": [";
        for (size_t t = 0; t < sb.Tracks.size(); ++t)
        {
            const UIAnimationTrack& tr = sb.Tracks[t];
            out += t == 0 ? "\n" : ",\n";
            out += "    { \"Target\": \"" + EscapeJson(tr.TargetName) + "\", \"Property\": \"" + UIAnimPropName(tr.Property) + "\", \"Keys\": [";
            for (size_t k = 0; k < tr.Keyframes.size(); ++k)
            {
                const UIKeyframe& kf = tr.Keyframes[k];
                if (k) out += ", ";
                out += "{ \"t\": " + FormatNum(kf.Time) + ", \"v\": " + FormatNum(kf.Value) + ", \"ease\": \"" + EasingName(kf.Easing) + "\" }";
            }
            out += "] }";
        }
        out += sb.Tracks.empty() ? "]\n" : "\n  ]\n";
        out += "}\n";
        return out;
    }

    bool LoadStoryboardJson(std::string_view text, UIStoryboard& out, std::string* outError)
    {
        try
        {
            const YAML::Node root = YAML::Load(std::string(text));
            if (!root || !root.IsMap())
            {
                if (outError) *outError = "Storyboard root must be an object";
                return false;
            }
            UIStoryboard sb;
            if (root["Name"]) sb.Name = root["Name"].as<std::string>();
            if (root["Duration"]) sb.Duration = std::max(0.1f, root["Duration"].as<float>());
            if (root["Loop"]) sb.Loop = root["Loop"].as<bool>();
            if (root["AutoReverse"]) sb.AutoReverse = root["AutoReverse"].as<bool>();
            if (const YAML::Node tracks = root["Tracks"]; tracks && tracks.IsSequence())
            {
                for (const YAML::Node& tn : tracks)
                {
                    UIAnimationTrack tr;
                    if (tn["Target"]) tr.TargetName = tn["Target"].as<std::string>();
                    if (!tn["Property"] || !ParseAnimProp(tn["Property"].as<std::string>(), tr.Property))
                        continue;
                    const YAML::Node keys = tn["Keys"] ? tn["Keys"] : tn["Keyframes"];
                    if (keys && keys.IsSequence())
                    {
                        for (const YAML::Node& kn : keys)
                        {
                            UIEasing ease = UIEasing::EaseOutCubic;
                            const YAML::Node en = kn["ease"] ? kn["ease"] : kn["Easing"];
                            if (en) ParseEasing(en.as<std::string>(), ease);
                            const YAML::Node tNode = kn["t"] ? kn["t"] : kn["Time"];
                            const YAML::Node vNode = kn["v"] ? kn["v"] : kn["Value"];
                            tr.SetKeyframe(tNode ? tNode.as<float>() : 0.0f, vNode ? vNode.as<float>() : 0.0f, ease);
                        }
                    }
                    sb.Tracks.push_back(std::move(tr));
                }
            }
            out = std::move(sb);
            return true;
        }
        catch (const std::exception& e)
        {
            if (outError) *outError = e.what();
            return false;
        }
    }

    std::filesystem::path UIDocument::AnimPath(const std::filesystem::path& nuiPath) { return WithSuffix(nuiPath, ".anim.json"); }
    std::filesystem::path UIDocument::CssPath(const std::filesystem::path& nuiPath) { return WithSuffix(nuiPath, ".nstyle"); }
    std::filesystem::path UIDocument::DataPath(const std::filesystem::path& nuiPath) { return WithSuffix(nuiPath, ".data.json"); }

    bool UIDocument::LoadFromXmlAndSidecars(std::string_view xml,
                                            std::string_view animJson,
                                            std::string_view css,
                                            std::string_view dataJson,
                                            std::string* outError)
    {
        Ref<UIElement> root = UIMarkup::LoadXmlString(xml, outError);
        if (!root)
            return false;
        Root = root;
        Storyboard = {};
        Storyboards.clear();
        Css = std::string(css);
        SampleData.Clear();

        if (!animJson.empty())
        {
            LoadStoryboardJson(animJson, Storyboard, nullptr);
            try
            {
                const YAML::Node animRoot = YAML::Load(std::string(animJson));
                if (const YAML::Node extras = animRoot["ExtraStoryboards"]; extras && extras.IsSequence())
                {
                    for (const YAML::Node& sn : extras)
                    {
                        YAML::Emitter em;
                        em << sn;
                        UIStoryboard extraSb;
                        if (LoadStoryboardJson(em.c_str(), extraSb, nullptr))
                            Storyboards.push_back(std::move(extraSb));
                    }
                }
            }
            catch (...) {}
        }
        if (!dataJson.empty())
            SampleData.LoadFromString(dataJson, nullptr);
        return true;
    }

    bool UIDocument::LoadFromBytes(const uint8_t* data, size_t size, std::string* outError)
    {
        if (!data || size == 0)
        {
            if (outError) *outError = "Empty UIDocument buffer";
            return false;
        }

        if (size >= 12)
        {
            uint32_t magic = 0;
            std::memcpy(&magic, data, 4);

            // Full v2 cooked document bundle ("NUID"): TREE + ANIM + SCSS + DATA
            if (magic == kNuidMagic)
            {
                size_t cursor = 4;
                uint32_t version = 0, flags = 0;
                if (!BinReadU32(data, size, cursor, version) || version != kNuidVersion ||
                    !BinReadU32(data, size, cursor, flags))
                {
                    if (outError) *outError = "Unsupported .nuib bundle version";
                    return false;
                }
                (void)flags;

                Ref<UIElement> loadedRoot;
                UIStoryboard loadedPrimary;
                std::vector<UIStoryboard> loadedExtras;
                std::string loadedCss;
                UIDataContext loadedData;

                while (cursor < size)
                {
                    uint32_t tag = 0, chunkSize = 0;
                    if (!BinReadU32(data, size, cursor, tag) || !BinReadU32(data, size, cursor, chunkSize) ||
                        cursor + chunkSize > size)
                    {
                        if (outError) *outError = "Corrupt .nuib v2 chunk table";
                        return false;
                    }
                    const uint8_t* chunkData = data + cursor;
                    cursor += chunkSize;

                    if (tag == kChunkTree)
                    {
                        loadedRoot = UIMarkup::LoadBinary(chunkData, chunkSize, outError);
                        if (!loadedRoot)
                            return false;
                    }
                    else if (tag == kChunkAnim)
                    {
                        size_t c = 0;
                        uint32_t count = 0;
                        if (!BinReadU32(chunkData, chunkSize, c, count))
                        {
                            if (outError) *outError = "Corrupt .nuib ANIM chunk";
                            return false;
                        }
                        if (count > 0)
                        {
                            if (!ReadStoryboardBin(chunkData, chunkSize, c, loadedPrimary))
                            {
                                if (outError) *outError = "Corrupt .nuib primary storyboard";
                                return false;
                            }
                            loadedExtras.reserve(count - 1);
                            for (uint32_t i = 1; i < count; ++i)
                            {
                                UIStoryboard sb;
                                if (!ReadStoryboardBin(chunkData, chunkSize, c, sb))
                                {
                                    if (outError) *outError = "Corrupt .nuib extra storyboard";
                                    return false;
                                }
                                loadedExtras.push_back(std::move(sb));
                            }
                        }
                    }
                    else if (tag == kChunkCss)
                    {
                        loadedCss.assign(reinterpret_cast<const char*>(chunkData), chunkSize);
                    }
                    else if (tag == kChunkData)
                    {
                        size_t c = 0;
                        if (!ReadDataContextBin(chunkData, chunkSize, c, loadedData))
                        {
                            if (outError) *outError = "Corrupt .nuib DATA chunk";
                            return false;
                        }
                    }
                    // Unknown future chunks are safely skipped.
                }

                if (!loadedRoot)
                {
                    if (outError) *outError = "Missing TREE chunk in .nuib v2 bundle";
                    return false;
                }

                Root = std::move(loadedRoot);
                Storyboard = std::move(loadedPrimary);
                Storyboards = std::move(loadedExtras);
                Css = std::move(loadedCss);
                SampleData = std::move(loadedData);
                return true;
            }

            // Raw UIMarkup binary tree ("NUIB" v1/v2)
            if (magic == kNuibTreeMagic)
            {
                Ref<UIElement> root = UIMarkup::LoadBinary(data, size, outError);
                if (!root)
                    return false;
                Root = std::move(root);
                Storyboard = {};
                Storyboards.clear();
                Css.clear();
                SampleData.Clear();
                return true;
            }
        }

        // XML fallback
        return LoadFromXmlAndSidecars(std::string_view(reinterpret_cast<const char*>(data), size), {}, {}, {}, outError);
    }

    bool UIDocument::CookToBinary(std::vector<uint8_t>& outBytes, bool includeSampleData) const
    {
        if (!Root)
            return false;

        std::vector<uint8_t> treeBytes;
        if (!UIMarkup::CookToBinary(*Root, treeBytes))
            return false;

        outBytes.clear();
        BinWriteU32(outBytes, kNuidMagic);
        BinWriteU32(outBytes, kNuidVersion);
        BinWriteU32(outBytes, 0u); // flags reserved

        // TREE chunk (includes VisualStateGroups + Triggers in .nuib tree v2)
        BinWriteChunk(outBytes, kChunkTree, treeBytes.data(), treeBytes.size());

        // ANIM chunk (primary + extra storyboards, zero JSON parsing at runtime)
        if (!Storyboard.Tracks.empty() || !Storyboards.empty())
        {
            std::vector<uint8_t> animBytes;
            const uint32_t totalSb = 1u + static_cast<uint32_t>(Storyboards.size());
            BinWriteU32(animBytes, totalSb);
            WriteStoryboardBin(animBytes, Storyboard);
            for (const UIStoryboard& sb : Storyboards)
                WriteStoryboardBin(animBytes, sb);
            BinWriteChunk(outBytes, kChunkAnim, animBytes.data(), animBytes.size());
        }

        // SCSS chunk (inline stylesheet rules & tokens)
        if (!Css.empty())
            BinWriteChunk(outBytes, kChunkCss, reinterpret_cast<const uint8_t*>(Css.data()), Css.size());

        // DATA chunk (optional default/sample data)
        if (includeSampleData && (!SampleData.GetValues().empty() || !SampleData.GetAllItems().empty()))
        {
            std::vector<uint8_t> dataBytes;
            WriteDataContextBin(dataBytes, SampleData);
            BinWriteChunk(outBytes, kChunkData, dataBytes.data(), dataBytes.size());
        }

        return true;
    }

    bool UIDocument::CookFile(const std::filesystem::path& nuiPath,
                              const std::filesystem::path& nuibPath,
                              std::string* outError,
                              bool includeSampleData)
    {
        UIDocument doc;
        if (!doc.Load(nuiPath, outError, false))
            return false;
        std::vector<uint8_t> bytes;
        if (!doc.CookToBinary(bytes, includeSampleData))
        {
            if (outError) *outError = "Failed to cook UIDocument to binary";
            return false;
        }
        std::error_code ec;
        if (nuibPath.has_parent_path())
            std::filesystem::create_directories(nuibPath.parent_path(), ec);
        std::ofstream out(nuibPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
            if (outError) *outError = "Could not write '" + nuibPath.string() + "'";
            return false;
        }
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return out.good();
    }

    bool UIDocument::Load(const std::filesystem::path& nuiPath, std::string* outError, bool preferCooked)
    {
        std::error_code ec;
        const bool isNuibExplicit = (nuiPath.extension() == ".nuib");
        std::filesystem::path nuibPath = nuiPath;
        nuibPath.replace_extension(".nuib");

        const bool nuiExists = std::filesystem::exists(nuiPath, ec);
        const bool nuibExists = std::filesystem::exists(nuibPath, ec);

        if (isNuibExplicit || (nuibExists && (preferCooked || !nuiExists)))
        {
            std::vector<uint8_t> bytes;
            if (ReadBinaryFile(isNuibExplicit ? nuiPath : nuibPath, bytes))
            {
                if (bytes.size() >= 4)
                {
                    uint32_t magic = 0;
                    std::memcpy(&magic, bytes.data(), 4);
                    if (magic == kNuidMagic)
                        return LoadFromBytes(bytes.data(), bytes.size(), outError);
                }
                if (!LoadFromBytes(bytes.data(), bytes.size(), outError))
                    return false;
                // Legacy v1 "NUIB" tree: still attempt to pick up sidecars if present next to it.
                std::string text;
                if (ReadTextFile(AnimPath(nuiPath), text))
                    LoadStoryboardJson(text, Storyboard, nullptr);
                ReadTextFile(CssPath(nuiPath), Css);
                if (std::filesystem::exists(DataPath(nuiPath), ec))
                    SampleData.LoadFromFile(DataPath(nuiPath), nullptr);
                return true;
            }
        }

        std::string xmlText;
        std::filesystem::path xmlPath = nuiPath;
        if (xmlPath.extension() != ".nui" && !std::filesystem::exists(xmlPath, ec))
            xmlPath.replace_extension(".nui");
        if (!ReadTextFile(xmlPath, xmlText))
        {
            if (outError) *outError = "Could not open '" + xmlPath.string() + "'";
            return false;
        }

        std::string animText, cssText, dataText;
        ReadTextFile(AnimPath(xmlPath), animText);
        ReadTextFile(CssPath(xmlPath), cssText);
        ReadTextFile(DataPath(xmlPath), dataText);
        return LoadFromXmlAndSidecars(xmlText, animText, cssText, dataText, outError);
    }

    bool UIDocument::Save(const std::filesystem::path& nuiPath) const
    {
        if (!Root || !UIMarkup::SaveXmlFile(*Root, nuiPath))
            return false;
        std::error_code ec;
        bool ok = true;
        if (!Storyboard.Tracks.empty() || !Storyboards.empty())
        {
            std::string json = SaveStoryboardJson(Storyboard);
            if (!Storyboards.empty())
            {
                const size_t closeBrace = json.rfind('}');
                if (closeBrace != std::string::npos)
                {
                    std::string extra = ",\n  \"ExtraStoryboards\": [\n";
                    for (size_t i = 0; i < Storyboards.size(); ++i)
                    {
                        if (i > 0) extra += ",\n";
                        extra += SaveStoryboardJson(Storyboards[i]);
                    }
                    extra += "  ]\n}\n";
                    // trim trailing whitespace before final '}'
                    size_t cut = closeBrace;
                    while (cut > 0 && (json[cut - 1] == '\n' || json[cut - 1] == '\r' || json[cut - 1] == ' '))
                        --cut;
                    json = json.substr(0, cut) + extra;
                }
            }
            ok &= WriteTextFile(AnimPath(nuiPath), json);
        }
        else
            std::filesystem::remove(AnimPath(nuiPath), ec);
        if (!Css.empty())
            ok &= WriteTextFile(CssPath(nuiPath), Css);
        if (!SampleData.GetValues().empty() || !SampleData.GetAllItems().empty())
            ok &= SampleData.SaveToFile(DataPath(nuiPath));
        return ok;
    }

    UIStoryboard* UIDocument::FindStoryboard(std::string_view name)
    {
        if (name.empty() || Storyboard.Name == name)
            return &Storyboard;
        for (UIStoryboard& sb : Storyboards)
            if (sb.Name == name)
                return &sb;
        return nullptr;
    }

    void UIDocument::PlayStoryboardByName(std::string_view name, bool restart)
    {
        if (UIStoryboard* sb = FindStoryboard(name))
        {
            if (restart)
            {
                sb->CurrentTime = 0.0f;
                sb->Reversing = false;
            }
            sb->Play();
        }
    }

    void UIDocument::StopStoryboardByName(std::string_view name)
    {
        if (UIStoryboard* sb = FindStoryboard(name))
            sb->Stop();
    }

    void UIDocument::PlayStoryboard(bool restart)
    {
        if (restart)
        {
            Storyboard.CurrentTime = 0.0f;
            Storyboard.Reversing = false;
        }
        Storyboard.Play();
        EvaluateStoryboardAt(Storyboard.CurrentTime);
    }

    void UIDocument::UpdateStoryboard(float dt)
    {
        if (!Root)
            return;
        auto applyFn = [this](const std::string& target, UIAnimProp prop, float v)
        {
            if (UIElement* el = UIDataContext::FindByName(Root.get(), target))
                ApplyAnimationValue(*el, prop, v);
        };
        Storyboard.Update(dt, applyFn);
        for (UIStoryboard& sb : Storyboards)
            sb.Update(dt, applyFn);
    }

    void UIDocument::EvaluateStoryboardAt(float timeSeconds)
    {
        if (!Root)
            return;
        Storyboard.Evaluate(timeSeconds, [this](const std::string& target, UIAnimProp prop, float v)
        {
            if (UIElement* el = UIDataContext::FindByName(Root.get(), target))
                ApplyAnimationValue(*el, prop, v);
        });
    }
}

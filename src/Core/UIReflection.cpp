#include "NoxUI/Core/UIReflection.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

#include "NoxUI/Layout/UILayout.h"
#include "NoxUI/Layout/UIScaleBox.h"
#include "NoxUI/Layout/UIWrapBox.h"
#include "NoxUI/Widgets/UIBadge.h"
#include "NoxUI/Widgets/UIButton.h"
#include "NoxUI/Widgets/UICheckBox.h"
#include "NoxUI/Widgets/UIDragScalar.h"
#include "NoxUI/Widgets/UIIcon.h"
#include "NoxUI/Widgets/UIImage.h"
#include "NoxUI/Widgets/UIItemsRepeater.h"
#include "NoxUI/Widgets/UILabel.h"
#include "NoxUI/Widgets/UILottie.h"
#include "NoxUI/Widgets/UIPath.h"
#include "NoxUI/Widgets/UIProgressBar.h"
#include "NoxUI/Widgets/UIScrollView.h"
#include "NoxUI/Widgets/UISeparator.h"
#include "NoxUI/Widgets/UISlider.h"
#include "NoxUI/Widgets/UITextInput.h"
#include "NoxUI/Widgets/UIToggleSwitch.h"
#include "NoxUI/Widgets/UIVideo.h"

namespace NoxUI
{
    namespace
    {
        std::string_view Trim(std::string_view sv)
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
                sv.remove_prefix(1);
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
                sv.remove_suffix(1);
            return sv;
        }

        bool ParseFloat(std::string_view sv, float& out)
        {
            sv = Trim(sv);
            if (sv.empty())
                return false;
            const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
            return ec == std::errc{} && ptr == sv.data() + sv.size() && std::isfinite(out);
        }

        bool ParseUInt(std::string_view sv, uint32_t& out)
        {
            sv = Trim(sv);
            if (sv.empty())
                return false;
            const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
            return ec == std::errc{} && ptr == sv.data() + sv.size();
        }

        bool ParseBool(std::string_view sv, bool& out)
        {
            sv = Trim(sv);
            if (sv == "true" || sv == "1" || sv == "yes") { out = true; return true; }
            if (sv == "false" || sv == "0" || sv == "no") { out = false; return true; }
            return false;
        }

        std::vector<std::string_view> Split(std::string_view sv, char sep)
        {
            std::vector<std::string_view> parts;
            size_t start = 0;
            while (start <= sv.size())
            {
                const size_t pos = sv.find(sep, start);
                if (pos == std::string_view::npos)
                {
                    parts.push_back(Trim(sv.substr(start)));
                    break;
                }
                parts.push_back(Trim(sv.substr(start, pos - start)));
                start = pos + 1;
            }
            return parts;
        }

        std::string FormatFloat(float v)
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.4g", static_cast<double>(v));
            return buf;
        }

        std::string FormatHexColor(const UIColor& c)
        {
            const auto toByte = [](float v) -> unsigned int {
                return static_cast<unsigned int>(std::clamp(std::lround(v * 255.0f), 0l, 255l));
            };
            char buf[16];
            const unsigned int r = toByte(c.r), g = toByte(c.g), b = toByte(c.b), a = toByte(c.a);
            if (a == 255u)
                std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", r, g, b);
            else
                std::snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", r, g, b, a);
            return buf;
        }

        bool ParseHexColor(std::string_view sv, UIColor& out)
        {
            sv = Trim(sv);
            if (sv.empty() || sv.front() != '#') return false;
            sv.remove_prefix(1);
            if (sv.size() != 6 && sv.size() != 8) return false;
            auto hexByte = [](std::string_view s, uint8_t& b) -> bool {
                unsigned int val = 0;
                const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val, 16);
                if (ec != std::errc{} || ptr != s.data() + s.size()) return false;
                b = static_cast<uint8_t>(val);
                return true;
            };
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (!hexByte(sv.substr(0, 2), r) || !hexByte(sv.substr(2, 2), g) || !hexByte(sv.substr(4, 2), b))
                return false;
            if (sv.size() == 8 && !hexByte(sv.substr(6, 2), a))
                return false;
            out = { r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f };
            return true;
        }

        std::string FormatThickness(const UIThickness& t)
        {
            if (t.Left == t.Top && t.Top == t.Right && t.Right == t.Bottom)
                return FormatFloat(t.Left);
            if (t.Left == t.Right && t.Top == t.Bottom)
                return FormatFloat(t.Left) + ", " + FormatFloat(t.Top);
            return FormatFloat(t.Left) + ", " + FormatFloat(t.Top) + ", " + FormatFloat(t.Right) + ", " + FormatFloat(t.Bottom);
        }

        bool ParseThickness(std::string_view sv, UIThickness& out)
        {
            const auto parts = Split(sv, ',');
            if (parts.size() == 1)
            {
                float v = 0.0f;
                if (!ParseFloat(parts[0], v)) return false;
                out = UIThickness::All(v);
                return true;
            }
            if (parts.size() == 2)
            {
                float h = 0.0f, v = 0.0f;
                if (!ParseFloat(parts[0], h) || !ParseFloat(parts[1], v)) return false;
                out = UIThickness::Symmetric(h, v);
                return true;
            }
            if (parts.size() == 4)
            {
                float l = 0, t = 0, r = 0, b = 0;
                if (!ParseFloat(parts[0], l) || !ParseFloat(parts[1], t) || !ParseFloat(parts[2], r) || !ParseFloat(parts[3], b))
                    return false;
                out = { l, t, r, b };
                return true;
            }
            return false;
        }

        // "x, y, width, height" in texels; empty: the whole picture.
        std::string FormatRegion(const glm::vec4& r)
        {
            if (r.z <= 0.0f || r.w <= 0.0f)
                return {};
            return FormatFloat(r.x) + ", " + FormatFloat(r.y) + ", " + FormatFloat(r.z) + ", " + FormatFloat(r.w);
        }

        bool ParseRegion(std::string_view sv, glm::vec4& out)
        {
            if (Trim(sv).empty()) { out = glm::vec4(0.0f); return true; }
            const std::vector<std::string_view> parts = Split(sv, ',');
            glm::vec4 r{ 0.0f };
            if (parts.size() != 4 || !ParseFloat(parts[0], r.x) || !ParseFloat(parts[1], r.y) || !ParseFloat(parts[2], r.z) || !ParseFloat(parts[3], r.w))
                return false;
            out = r;
            return true;
        }

        bool ParseFilter(std::string_view sv, bool& nearest)
        {
            sv = Trim(sv);
            if (sv.empty() || sv == "Linear") { nearest = false; return true; }
            if (sv == "Nearest") { nearest = true; return true; }
            return false;
        }

        bool ParseGridLengths(std::string_view sv, std::vector<UIGridLength>& out)
        {
            out.clear();
            const auto parts = Split(sv, ',');
            for (std::string_view part : parts)
            {
                if (part.empty())
                    continue;
                if (part == "Auto" || part == "auto")
                {
                    out.push_back(UIGridLength::Auto());
                }
                else if (part.back() == '*')
                {
                    const std::string_view num = Trim(part.substr(0, part.size() - 1));
                    float w = 1.0f;
                    if (!num.empty() && !ParseFloat(num, w))
                        return false;
                    out.push_back(UIGridLength::Star(w));
                }
                else
                {
                    if (part.size() > 2 && part.substr(part.size() - 2) == "px")
                        part = Trim(part.substr(0, part.size() - 2));
                    float px = 0.0f;
                    if (!ParseFloat(part, px))
                        return false;
                    out.push_back(UIGridLength::Px(px));
                }
            }
            return true;
        }

        std::string FormatGridLengths(const std::vector<UIGridLength>& defs)
        {
            std::string s;
            for (size_t i = 0; i < defs.size(); ++i)
            {
                if (i > 0) s += ", ";
                if (defs[i].Type == UIGridLength::Unit::Auto) s += "Auto";
                else if (defs[i].Type == UIGridLength::Unit::Pixel) s += FormatFloat(defs[i].Value);
                else s += (defs[i].Value == 1.0f ? "*" : FormatFloat(defs[i].Value) + "*");
            }
            return s;
        }

        std::string AlignmentToStr(UIAlignment a)
        {
            switch (a)
            {
            case UIAlignment::Start:   return "Start";
            case UIAlignment::Center:  return "Center";
            case UIAlignment::End:     return "End";
            case UIAlignment::Stretch: return "Stretch";
            }
            return "Stretch";
        }

        bool StrToAlignment(std::string_view sv, UIAlignment& out)
        {
            sv = Trim(sv);
            if (sv == "Start" || sv == "Left" || sv == "Top") { out = UIAlignment::Start; return true; }
            if (sv == "Center") { out = UIAlignment::Center; return true; }
            if (sv == "End" || sv == "Right" || sv == "Bottom") { out = UIAlignment::End; return true; }
            if (sv == "Stretch") { out = UIAlignment::Stretch; return true; }
            return false;
        }

        std::string DockToStr(UIDock d)
        {
            switch (d)
            {
            case UIDock::Left:   return "Left";
            case UIDock::Top:    return "Top";
            case UIDock::Right:  return "Right";
            case UIDock::Bottom: return "Bottom";
            case UIDock::Fill:   return "Fill";
            }
            return "Left";
        }

        bool StrToDock(std::string_view sv, UIDock& out)
        {
            sv = Trim(sv);
            if (sv == "Left") { out = UIDock::Left; return true; }
            if (sv == "Top") { out = UIDock::Top; return true; }
            if (sv == "Right") { out = UIDock::Right; return true; }
            if (sv == "Bottom") { out = UIDock::Bottom; return true; }
            if (sv == "Fill") { out = UIDock::Fill; return true; }
            return false;
        }

        std::string VisibilityToStr(UIVisibility v)
        {
            switch (v)
            {
            case UIVisibility::Visible:   return "Visible";
            case UIVisibility::Hidden:    return "Hidden";
            case UIVisibility::Collapsed: return "Collapsed";
            }
            return "Visible";
        }

        bool StrToVisibility(std::string_view sv, UIVisibility& out)
        {
            sv = Trim(sv);
            if (sv == "Visible") { out = UIVisibility::Visible; return true; }
            if (sv == "Hidden") { out = UIVisibility::Hidden; return true; }
            if (sv == "Collapsed") { out = UIVisibility::Collapsed; return true; }
            return false;
        }

        bool StrToAnchorPreset(std::string_view sv, UIAnchorPreset& out)
        {
            sv = Trim(sv);
            if (sv == "TopLeft") { out = UIAnchorPreset::TopLeft; return true; }
            if (sv == "TopCenter") { out = UIAnchorPreset::TopCenter; return true; }
            if (sv == "TopRight") { out = UIAnchorPreset::TopRight; return true; }
            if (sv == "CenterLeft") { out = UIAnchorPreset::CenterLeft; return true; }
            if (sv == "Center") { out = UIAnchorPreset::Center; return true; }
            if (sv == "CenterRight") { out = UIAnchorPreset::CenterRight; return true; }
            if (sv == "BottomLeft") { out = UIAnchorPreset::BottomLeft; return true; }
            if (sv == "BottomCenter") { out = UIAnchorPreset::BottomCenter; return true; }
            if (sv == "BottomRight") { out = UIAnchorPreset::BottomRight; return true; }
            if (sv == "TopWide") { out = UIAnchorPreset::TopWide; return true; }
            if (sv == "BottomWide") { out = UIAnchorPreset::BottomWide; return true; }
            if (sv == "LeftWide") { out = UIAnchorPreset::LeftWide; return true; }
            if (sv == "RightWide") { out = UIAnchorPreset::RightWide; return true; }
            if (sv == "FullRect") { out = UIAnchorPreset::FullRect; return true; }
            return false;
        }

        std::string AnchorPresetToStr(const UIVec2& mn, const UIVec2& mx)
        {
            auto eq = [](float a, float b) { return std::abs(a - b) < 1e-3f; };
            auto match = [&](float x0, float y0, float x1, float y1) {
                return eq(mn.x, x0) && eq(mn.y, y0) && eq(mx.x, x1) && eq(mx.y, y1);
            };
            if (match(0.0f, 0.0f, 0.0f, 0.0f)) return ""; // default TopLeft
            if (match(0.5f, 0.0f, 0.5f, 0.0f)) return "TopCenter";
            if (match(1.0f, 0.0f, 1.0f, 0.0f)) return "TopRight";
            if (match(0.0f, 0.5f, 0.0f, 0.5f)) return "CenterLeft";
            if (match(0.5f, 0.5f, 0.5f, 0.5f)) return "Center";
            if (match(1.0f, 0.5f, 1.0f, 0.5f)) return "CenterRight";
            if (match(0.0f, 1.0f, 0.0f, 1.0f)) return "BottomLeft";
            if (match(0.5f, 1.0f, 0.5f, 1.0f)) return "BottomCenter";
            if (match(1.0f, 1.0f, 1.0f, 1.0f)) return "BottomRight";
            if (match(0.0f, 0.0f, 1.0f, 0.0f)) return "TopWide";
            if (match(0.0f, 1.0f, 1.0f, 1.0f)) return "BottomWide";
            if (match(0.0f, 0.0f, 0.0f, 1.0f)) return "LeftWide";
            if (match(1.0f, 0.0f, 1.0f, 1.0f)) return "RightWide";
            if (match(0.0f, 0.0f, 1.0f, 1.0f)) return "FullRect";
            return "";
        }

        bool ParseVec2(std::string_view sv, UIVec2& out)
        {
            const auto parts = Split(sv, ',');
            if (parts.size() != 2) return false;
            return ParseFloat(parts[0], out.x) && ParseFloat(parts[1], out.y);
        }

        std::string FormatVec2(const UIVec2& v)
        {
            return FormatFloat(v.x) + ", " + FormatFloat(v.y);
        }

        bool ParseCornerRadius(std::string_view sv, UICornerRadius& out)
        {
            const auto parts = Split(sv, ',');
            if (parts.size() == 1)
            {
                float r = 0.0f;
                if (!ParseFloat(parts[0], r)) return false;
                out = UICornerRadius::All(r);
                return true;
            }
            if (parts.size() == 4)
            {
                float tl = 0, tr = 0, br = 0, bl = 0;
                if (!ParseFloat(parts[0], tl) || !ParseFloat(parts[1], tr) ||
                    !ParseFloat(parts[2], br) || !ParseFloat(parts[3], bl))
                    return false;
                out = { tl, tr, br, bl };
                return true;
            }
            return false;
        }

        std::string FormatCornerRadius(const UICornerRadius& r)
        {
            if (r.TopLeft == r.TopRight && r.TopRight == r.BottomRight && r.BottomRight == r.BottomLeft)
                return FormatFloat(r.TopLeft);
            return FormatFloat(r.TopLeft) + ", " + FormatFloat(r.TopRight) + ", " +
                   FormatFloat(r.BottomRight) + ", " + FormatFloat(r.BottomLeft);
        }
    }

    UIRegistry& UIRegistry::Get()
    {
        static UIRegistry instance;
        instance.EnsureBuiltinsRegistered();
        return instance;
    }

    void UIRegistry::RegisterType(UIWidgetTypeInfo info)
    {
        if (info.TagName.empty())
            return;
        m_Types[info.TagName] = std::move(info);
    }

    static std::string_view NormalizeTagAlias(std::string_view tagName)
    {
        if (tagName == "OverlayBox")
            return "Overlay";
        return tagName;
    }

    Ref<UIElement> UIRegistry::Create(std::string_view tagName) const
    {
        tagName = NormalizeTagAlias(tagName);
        if (auto it = m_Types.find(tagName); it != m_Types.end() && it->second.Factory)
            return it->second.Factory();
        return nullptr;
    }

    const UIWidgetTypeInfo* UIRegistry::FindType(std::string_view tagName) const
    {
        tagName = NormalizeTagAlias(tagName);
        if (auto it = m_Types.find(tagName); it != m_Types.end())
            return &it->second;
        return nullptr;
    }

    std::string_view UIRegistry::GetTagName(const UIElement& element) const
    {
        if (const auto* stack = dynamic_cast<const UIStackBox*>(&element))
            return stack->Orientation == UIOrientation::Horizontal ? "HStack" : "VStack";
        if (dynamic_cast<const UIGrid*>(&element)) return "Grid";
        if (dynamic_cast<const UIDockPanel*>(&element)) return "DockPanel";
        if (dynamic_cast<const UICanvas*>(&element)) return "Canvas";
        if (dynamic_cast<const UIOverlayBox*>(&element)) return "Overlay";
        if (dynamic_cast<const UIScaleBox*>(&element)) return "ScaleBox";
        if (dynamic_cast<const UIWrapBox*>(&element)) return "WrapBox";
        if (dynamic_cast<const UIScrollView*>(&element)) return "ScrollView";
        if (dynamic_cast<const UISpacer*>(&element)) return "Spacer";
        if (dynamic_cast<const UILabel*>(&element)) return "Label";
        if (dynamic_cast<const UIButton*>(&element)) return "Button";
        if (dynamic_cast<const UICheckBox*>(&element)) return "CheckBox";
        if (dynamic_cast<const UIToggleSwitch*>(&element)) return "ToggleSwitch";
        if (dynamic_cast<const UISlider*>(&element)) return "Slider";
        if (dynamic_cast<const UIDragScalar*>(&element)) return "DragScalar";
        if (dynamic_cast<const UITextInput*>(&element)) return "TextInput";
        if (dynamic_cast<const UIProgressBar*>(&element)) return "ProgressBar";
        if (dynamic_cast<const UISeparator*>(&element)) return "Separator";
        if (dynamic_cast<const UIBadge*>(&element)) return "Badge";
        if (dynamic_cast<const UIIcon*>(&element)) return "Icon";
        if (dynamic_cast<const UIImage*>(&element)) return "Image";
        if (dynamic_cast<const UILottie*>(&element)) return "Lottie";
        if (dynamic_cast<const UIVideo*>(&element)) return "Video";
        if (dynamic_cast<const UIItemsRepeater*>(&element)) return "ItemsRepeater";
        if (dynamic_cast<const UIPath*>(&element)) return "Path";
        return "Element";
    }

    std::vector<UIPropertyDesc> UIRegistry::GetAllProperties(std::string_view tagName) const
    {
        std::vector<const UIWidgetTypeInfo*> chain;
        std::string_view cur = tagName;
        for (int depth = 0; depth < 16 && !cur.empty(); ++depth)
        {
            const UIWidgetTypeInfo* info = FindType(cur);
            if (!info)
                break;
            chain.push_back(info);
            cur = info->BaseTagName;
        }
        std::vector<UIPropertyDesc> result;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        {
            for (const UIPropertyDesc& prop : (*it)->Properties)
            {
                auto existing = std::find_if(result.begin(), result.end(), [&](const UIPropertyDesc& p) { return p.Name == prop.Name; });
                if (existing != result.end())
                    *existing = prop;
                else
                    result.push_back(prop);
            }
        }
        return result;
    }

    bool UIRegistry::SetProperty(UIElement& element, std::string_view propName, std::string_view value) const
    {
        const std::string_view tag = GetTagName(element);
        std::string_view cur = tag;
        for (int depth = 0; depth < 16 && !cur.empty(); ++depth)
        {
            const UIWidgetTypeInfo* info = FindType(cur);
            if (!info)
                break;
            for (const UIPropertyDesc& prop : info->Properties)
            {
                if (prop.Name == propName && prop.SetString)
                    return prop.SetString(element, value);
            }
            cur = info->BaseTagName;
        }
        return false;
    }

    bool UIRegistry::GetProperty(const UIElement& element, std::string_view propName, std::string& outValue) const
    {
        const std::string_view tag = GetTagName(element);
        std::string_view cur = tag;
        for (int depth = 0; depth < 16 && !cur.empty(); ++depth)
        {
            const UIWidgetTypeInfo* info = FindType(cur);
            if (!info)
                break;
            for (const UIPropertyDesc& prop : info->Properties)
            {
                if (prop.Name == propName && prop.GetString)
                {
                    outValue = prop.GetString(element);
                    return true;
                }
            }
            cur = info->BaseTagName;
        }
        return false;
    }

    std::vector<std::string> UIRegistry::GetRegisteredTags() const
    {
        std::vector<std::string> tags;
        tags.reserve(m_Types.size());
        for (const auto& [k, v] : m_Types)
            tags.push_back(k);
        std::sort(tags.begin(), tags.end());
        return tags;
    }

    void UIRegistry::EnsureBuiltinsRegistered()
    {
        if (m_BuiltinsRegistered)
            return;
        m_BuiltinsRegistered = true;

        // Base UIElement properties
        std::vector<UIPropertyDesc> baseProps = {
            { "Name", "Identity", UIPropKind::String,
              [](const UIElement& e) { return e.Name; },
              [](UIElement& e, std::string_view v) { e.Name = std::string(v); return true; } },
            { "StyleClass", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.StyleClass; },
              [](UIElement& e, std::string_view v) { e.StyleClass = std::string(v); return true; } },
            { "Variant", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.StyleVariant; },
              [](UIElement& e, std::string_view v) { e.StyleVariant = std::string(v); return true; } },
            { "Classes", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  std::string s;
                  for (size_t i = 0; i < e.StyleClasses.size(); ++i) { if (i) s += ' '; s += e.StyleClasses[i]; }
                  return s;
              },
              [](UIElement& e, std::string_view v) {
                  e.StyleClasses.clear();
                  std::istringstream iss{ std::string(v) };
                  std::string tok;
                  while (iss >> tok) e.StyleClasses.push_back(std::move(tok));
                  return true;
              } },
            { "Tooltip", "General", UIPropKind::String,
              [](const UIElement& e) { return e.Tooltip; },
              [](UIElement& e, std::string_view v) { e.Tooltip = std::string(v); return true; } },
            { "Command", "Events", UIPropKind::String,
              [](const UIElement& e) { return e.Command; },
              [](UIElement& e, std::string_view v) { e.Command = std::string(Trim(v)); return true; } },
            { "CommandParameter", "Events", UIPropKind::String,
              [](const UIElement& e) { return e.CommandParameter; },
              [](UIElement& e, std::string_view v) { e.CommandParameter = std::string(v); return true; } },
            { "Visible", "Layout", UIPropKind::Bool,
              [](const UIElement& e) { return e.Visible ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, e.Visible); } },
            { "Visibility", "Layout", UIPropKind::String,
              [](const UIElement& e) { return VisibilityToStr(e.Visibility); },
              [](UIElement& e, std::string_view v) { return StrToVisibility(v, e.Visibility); } },
            { "Opacity", "Style", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(e.Opacity); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.Opacity); } },
            { "DrawBackground", "Style", UIPropKind::Bool,
              [](const UIElement& e) { return e.DrawBackground ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, e.DrawBackground); } },
            { "Width", "Layout", UIPropKind::String,
              [](const UIElement& e) {
                  if (e.WidthMode == UISizeMode::Fill) return std::string("Fill");
                  if (e.WidthMode == UISizeMode::Fixed) return FormatFloat(e.FixedSize.x);
                  return std::string("Auto");
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v == "Auto") { e.WidthMode = UISizeMode::Auto; return true; }
                  if (v == "Fill" || v == "*") { e.WidthMode = UISizeMode::Fill; return true; }
                  float px = 0.0f;
                  if (!ParseFloat(v, px)) return false;
                  e.WidthMode = UISizeMode::Fixed;
                  e.FixedSize.x = px;
                  return true;
              } },
            { "Height", "Layout", UIPropKind::String,
              [](const UIElement& e) {
                  if (e.HeightMode == UISizeMode::Fill) return std::string("Fill");
                  if (e.HeightMode == UISizeMode::Fixed) return FormatFloat(e.FixedSize.y);
                  return std::string("Auto");
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v == "Auto") { e.HeightMode = UISizeMode::Auto; return true; }
                  if (v == "Fill" || v == "*") { e.HeightMode = UISizeMode::Fill; return true; }
                  float px = 0.0f;
                  if (!ParseFloat(v, px)) return false;
                  e.HeightMode = UISizeMode::Fixed;
                  e.FixedSize.y = px;
                  return true;
              } },
            { "Padding", "Layout", UIPropKind::Thickness,
              [](const UIElement& e) { return FormatThickness(e.Padding); },
              [](UIElement& e, std::string_view v) { return ParseThickness(v, e.Padding); } },
            { "Margin", "Layout", UIPropKind::Thickness,
              [](const UIElement& e) { return FormatThickness(e.Margin); },
              [](UIElement& e, std::string_view v) { return ParseThickness(v, e.Margin); } },
            { "HAlign", "Layout", UIPropKind::String,
              [](const UIElement& e) { return AlignmentToStr(e.HAlign); },
              [](UIElement& e, std::string_view v) { return StrToAlignment(v, e.HAlign); } },
            { "VAlign", "Layout", UIPropKind::String,
              [](const UIElement& e) { return AlignmentToStr(e.VAlign); },
              [](UIElement& e, std::string_view v) { return StrToAlignment(v, e.VAlign); } },
            { "Dock", "Layout", UIPropKind::String,
              [](const UIElement& e) { return DockToStr(e.Dock); },
              [](UIElement& e, std::string_view v) { return StrToDock(v, e.Dock); } },
            { "GridRow", "Grid", UIPropKind::Int,
              [](const UIElement& e) { return std::to_string(e.GridRow); },
              [](UIElement& e, std::string_view v) { return ParseUInt(v, e.GridRow); } },
            { "GridColumn", "Grid", UIPropKind::Int,
              [](const UIElement& e) { return std::to_string(e.GridColumn); },
              [](UIElement& e, std::string_view v) { return ParseUInt(v, e.GridColumn); } },
            { "GridRowSpan", "Grid", UIPropKind::Int,
              [](const UIElement& e) { return std::to_string(e.GridRowSpan); },
              [](UIElement& e, std::string_view v) { return ParseUInt(v, e.GridRowSpan); } },
            { "GridColumnSpan", "Grid", UIPropKind::Int,
              [](const UIElement& e) { return std::to_string(e.GridColumnSpan); },
              [](UIElement& e, std::string_view v) { return ParseUInt(v, e.GridColumnSpan); } },
            { "Anchor", "Canvas", UIPropKind::String,
              [](const UIElement& e) { return AnchorPresetToStr(e.AnchorMin, e.AnchorMax); },
              [](UIElement& e, std::string_view v) {
                  UIAnchorPreset p{};
                  if (!StrToAnchorPreset(v, p)) return false;
                  e.SetAnchorPreset(p, e.AnchorOffsets);
                  return true;
              } },
            { "AnchorOffsets", "Canvas", UIPropKind::Thickness,
              [](const UIElement& e) { return FormatThickness(e.AnchorOffsets); },
              [](UIElement& e, std::string_view v) { return ParseThickness(v, e.AnchorOffsets); } },
            { "ClipChildren", "Layout", UIPropKind::Bool,
              [](const UIElement& e) { return e.ClipChildren ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, e.ClipChildren); } },
            { "FlexWeight", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return e.FlexWeight != 1.0f ? FormatFloat(e.FlexWeight) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.FlexWeight); } },
            { "Bg", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  if (!e.InlineStyle.FillToken.empty()) return e.InlineStyle.FillToken;
                  if (e.InlineStyle.FillColor) return FormatHexColor(*e.InlineStyle.FillColor);
                  return std::string();
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v.empty()) { e.DrawBackground = false; e.InlineStyle.FillToken.clear(); e.InlineStyle.FillColor.reset(); return true; }
                  e.DrawBackground = true;
                  UIColor c{};
                  if (ParseHexColor(v, c)) { e.InlineStyle.FillToken.clear(); e.InlineStyle.FillColor = c; return true; }
                  e.InlineStyle.FillColor.reset();
                  e.InlineStyle.FillToken = std::string(v);
                  return true;
              } },
            { "BgBottom", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.InlineStyle.FillColorBottom ? FormatHexColor(*e.InlineStyle.FillColorBottom) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  e.DrawBackground = true;
                  e.InlineStyle.UseGradient = true;
                  e.InlineStyle.FillColorBottom = c;
                  return true;
              } },
            { "Gradient", "Style", UIPropKind::Bool,
              [](const UIElement& e) { return e.InlineStyle.UseGradient.value_or(false) ? "true" : "false"; },
              [](UIElement& e, std::string_view v) {
                  bool b = false;
                  if (!ParseBool(v, b)) return false;
                  e.InlineStyle.UseGradient = b;
                  return true;
              } },
            { "TextColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  if (!e.InlineStyle.TextToken.empty()) return e.InlineStyle.TextToken;
                  if (e.InlineStyle.TextColor) return FormatHexColor(*e.InlineStyle.TextColor);
                  return std::string();
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v.empty()) { e.InlineStyle.TextToken.clear(); e.InlineStyle.TextColor.reset(); return true; }
                  UIColor c{};
                  if (ParseHexColor(v, c)) { e.InlineStyle.TextToken.clear(); e.InlineStyle.TextColor = c; return true; }
                  e.InlineStyle.TextColor.reset();
                  e.InlineStyle.TextToken = std::string(v);
                  return true;
              } },
            { "FontSize", "Style", UIPropKind::Float,
              [](const UIElement& e) { return e.InlineStyle.FontSize ? FormatFloat(*e.InlineStyle.FontSize) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  float fs = 0.0f;
                  if (!ParseFloat(v, fs)) return false;
                  e.InlineStyle.FontSize = fs;
                  return true;
              } },
            { "Font", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.FontName; },
              [](UIElement& e, std::string_view v) { e.FontName = std::string(Trim(v)); return true; } },
            { "BorderColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  if (!e.InlineStyle.BorderToken.empty()) return e.InlineStyle.BorderToken;
                  if (e.InlineStyle.BorderColor) return FormatHexColor(*e.InlineStyle.BorderColor);
                  return std::string();
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v.empty()) { e.InlineStyle.BorderToken.clear(); e.InlineStyle.BorderColor.reset(); return true; }
                  UIColor c{};
                  if (ParseHexColor(v, c)) { e.InlineStyle.BorderToken.clear(); e.InlineStyle.BorderColor = c; return true; }
                  e.InlineStyle.BorderColor.reset();
                  e.InlineStyle.BorderToken = std::string(v);
                  return true;
              } },
            { "BorderThickness", "Style", UIPropKind::Float,
              [](const UIElement& e) { return e.InlineStyle.BorderThickness ? FormatFloat(*e.InlineStyle.BorderThickness) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  float t = 0.0f;
                  if (!ParseFloat(v, t)) return false;
                  e.InlineStyle.BorderThickness = t;
                  return true;
              } },
            { "ShadowColor", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.InlineStyle.ShadowColor ? FormatHexColor(*e.InlineStyle.ShadowColor) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  e.InlineStyle.ShadowColor = c;
                  return true;
              } },
            { "ShadowBlur", "Style", UIPropKind::Float,
              [](const UIElement& e) { return e.InlineStyle.ShadowBlur ? FormatFloat(*e.InlineStyle.ShadowBlur) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  float b = 0.0f;
                  if (!ParseFloat(v, b)) return false;
                  e.InlineStyle.ShadowBlur = b;
                  return true;
              } },
            { "ShadowOffset", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.InlineStyle.ShadowOffset ? FormatVec2(*e.InlineStyle.ShadowOffset) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  UIVec2 off{};
                  if (!ParseVec2(v, off)) return false;
                  e.InlineStyle.ShadowOffset = off;
                  return true;
              } },
            { "Radius", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.InlineStyle.CornerRadius ? FormatCornerRadius(*e.InlineStyle.CornerRadius) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  UICornerRadius r{};
                  if (!ParseCornerRadius(v, r)) return false;
                  e.InlineStyle.CornerRadius = r;
                  return true;
              } },
            { "HoverBg", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.HoverFillColor ? FormatHexColor(*e.HoverFillColor) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  if (Trim(v).empty()) { e.HoverFillColor.reset(); return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  e.HoverFillColor = c;
                  return true;
              } },
            { "HoverBorderColor", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.HoverBorderColor ? FormatHexColor(*e.HoverBorderColor) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  if (Trim(v).empty()) { e.HoverBorderColor.reset(); return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  e.HoverBorderColor = c;
                  return true;
              } },
            { "PressBg", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.PressFillColor ? FormatHexColor(*e.PressFillColor) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  if (Trim(v).empty()) { e.PressFillColor.reset(); return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  e.PressFillColor = c;
                  return true;
              } },
            { "HoverScale", "Transform", UIPropKind::Float,
              [](const UIElement& e) { return e.HoverScale != 1.0f ? FormatFloat(e.HoverScale) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.HoverScale); } },
            { "Interactive", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return e.Interactive ? "true" : "false"; },
              [](UIElement& e, std::string_view v) {
                  bool b = false;
                  if (!ParseBool(v, b)) return false;
                  e.Interactive = b;
                  if (b) e.HitTestMode = UIHitTestMode::Self;
                  return true;
              } },
            { "TranslateX", "Transform", UIPropKind::Float,
              [](const UIElement& e) { return e.RenderTransform.Translate.x != 0.0f ? FormatFloat(e.RenderTransform.Translate.x) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.RenderTransform.Translate.x); } },
            { "TranslateY", "Transform", UIPropKind::Float,
              [](const UIElement& e) { return e.RenderTransform.Translate.y != 0.0f ? FormatFloat(e.RenderTransform.Translate.y) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.RenderTransform.Translate.y); } },
            { "ScaleX", "Transform", UIPropKind::Float,
              [](const UIElement& e) { return e.RenderTransform.Scale.x != 1.0f ? FormatFloat(e.RenderTransform.Scale.x) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.RenderTransform.Scale.x); } },
            { "ScaleY", "Transform", UIPropKind::Float,
              [](const UIElement& e) { return e.RenderTransform.Scale.y != 1.0f ? FormatFloat(e.RenderTransform.Scale.y) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.RenderTransform.Scale.y); } },
            { "Rotation", "Transform", UIPropKind::Float,
              [](const UIElement& e) { return e.RenderTransform.Rotation != 0.0f ? FormatFloat(e.RenderTransform.Rotation) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.RenderTransform.Rotation); } },
            { "Skew", "Transform", UIPropKind::String,
              [](const UIElement& e) { return (e.RenderTransform.Skew.x != 0.0f || e.RenderTransform.Skew.y != 0.0f) ? FormatVec2(e.RenderTransform.Skew) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseVec2(v, e.RenderTransform.Skew); } },
            { "Origin", "Transform", UIPropKind::String,
              [](const UIElement& e) { return (e.RenderTransform.Pivot.x != 0.5f || e.RenderTransform.Pivot.y != 0.5f) ? FormatVec2(e.RenderTransform.Pivot) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseVec2(v, e.RenderTransform.Pivot); } },
            { "BlendMode", "Appearance", UIPropKind::String,
              [](const UIElement& e) -> std::string {
                  switch (e.BlendMode) {
                  case UIBlendMode::Additive: return "Additive";
                  case UIBlendMode::Screen:   return "Screen";
                  case UIBlendMode::Multiply: return "Multiply";
                  default: return {};
                  }
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v.empty() || v == "Normal") { e.BlendMode = UIBlendMode::Normal; return true; }
                  if (v == "Additive" || v == "Add") { e.BlendMode = UIBlendMode::Additive; return true; }
                  if (v == "Screen") { e.BlendMode = UIBlendMode::Screen; return true; }
                  if (v == "Multiply") { e.BlendMode = UIBlendMode::Multiply; return true; }
                  return false;
              } },
            { "BlurRadius", "Effects", UIPropKind::Float,
              [](const UIElement& e) { return e.BlurRadius > 0.0f ? FormatFloat(e.BlurRadius) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.BlurRadius); } },
            { "VignetteStrength", "Effects", UIPropKind::Float,
              [](const UIElement& e) { return e.VignetteStrength > 0.0f ? FormatFloat(e.VignetteStrength) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.VignetteStrength); } },
            { "VignetteSize", "Effects", UIPropKind::Float,
              [](const UIElement& e) { return e.VignetteStrength > 0.0f ? FormatFloat(e.VignetteSize) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.VignetteSize); } },
            { "VignetteColor", "Effects", UIPropKind::String,
              [](const UIElement& e) { return e.VignetteStrength > 0.0f ? FormatHexColor(e.VignetteColor) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseHexColor(v, e.VignetteColor); } },
            { "NoiseAmount", "Effects", UIPropKind::Float,
              [](const UIElement& e) { return e.NoiseAmount > 0.0f ? FormatFloat(e.NoiseAmount) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.NoiseAmount); } },
            { "NoiseMonochromatic", "Effects", UIPropKind::Bool,
              [](const UIElement& e) { return e.NoiseAmount > 0.0f && !e.NoiseMonochromatic ? std::string("false") : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, e.NoiseMonochromatic); } },
            { "NoiseSeed", "Effects", UIPropKind::Float,
              [](const UIElement& e) { return e.NoiseSeed != 0.0f ? FormatFloat(e.NoiseSeed) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.NoiseSeed); } },
            { "GradientAngle", "Style", UIPropKind::Float,
              [](const UIElement& e) { return e.GradientAngle != 0.0f ? FormatFloat(e.GradientAngle) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.GradientAngle); } },
            { "RadialGradient", "Style", UIPropKind::Bool,
              [](const UIElement& e) { return e.UseRadialGradient ? std::string("true") : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, e.UseRadialGradient); } },
            { "FillImage", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.FillImage; },
              [](UIElement& e, std::string_view v) { e.FillImage = std::string(Trim(v)); return true; } },
            { "HoverFillImage", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.HoverFillImage; },
              [](UIElement& e, std::string_view v) { e.HoverFillImage = std::string(Trim(v)); return true; } },
            { "PressFillImage", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.PressFillImage; },
              [](UIElement& e, std::string_view v) { e.PressFillImage = std::string(Trim(v)); return true; } },
            { "FillImageRegion", "Style", UIPropKind::String,
              [](const UIElement& e) { return FormatRegion(e.FillImageRegion); },
              [](UIElement& e, std::string_view v) { return ParseRegion(v, e.FillImageRegion); } },
            { "FillImageSlice", "Style", UIPropKind::Thickness,
              [](const UIElement& e) { return FormatThickness(e.FillImageSlice); },
              [](UIElement& e, std::string_view v) { return ParseThickness(v, e.FillImageSlice); } },
            { "FillImageFilter", "Style", UIPropKind::String,
              [](const UIElement& e) { return e.FillImageNearest ? std::string("Nearest") : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFilter(v, e.FillImageNearest); } },
            { "TextGlowColor", "Effects", UIPropKind::String,
              [](const UIElement& e) { return e.TextGlowBlur > 0.0f ? FormatHexColor(e.TextGlowColor) : std::string(); },
              [](UIElement& e, std::string_view v) {
                  if (Trim(v).empty()) { e.TextGlowColor = { 0, 0, 0, 0 }; return true; }
                  return ParseHexColor(v, e.TextGlowColor);
              } },
            { "TextGlowBlur", "Effects", UIPropKind::Float,
              [](const UIElement& e) { return e.TextGlowBlur > 0.0f ? FormatFloat(e.TextGlowBlur) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, e.TextGlowBlur); } },
            { "MinSize", "Layout", UIPropKind::String,
              [](const UIElement& e) { return (e.MinSize.x > 0.0f || e.MinSize.y > 0.0f) ? FormatVec2(e.MinSize) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseVec2(v, e.MinSize); } },
            { "MaxSize", "Layout", UIPropKind::String,
              [](const UIElement& e) { return (e.MaxSize.x < 1e5f || e.MaxSize.y < 1e5f) ? FormatVec2(e.MaxSize) : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseVec2(v, e.MaxSize); } },
            { "HitTest", "Behavior", UIPropKind::String,
              [](const UIElement& e) -> std::string {
                  if (e.HitTestMode == UIHitTestMode::None) return "None";
                  if (e.HitTestMode == UIHitTestMode::Self) return "Self";
                  return {};
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v == "None") { e.HitTestMode = UIHitTestMode::None; return true; }
                  if (v == "Self") { e.HitTestMode = UIHitTestMode::Self; return true; }
                  if (v == "PassThrough" || v.empty()) { e.HitTestMode = UIHitTestMode::PassThrough; return true; }
                  return false;
              } },
            { "Locked", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return e.Locked ? std::string("true") : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, e.Locked); } }
        };
        Register<UIElement>("Element", "", std::move(baseProps));

        // Layouts
        auto stackProps = []() -> std::vector<UIPropertyDesc> {
            return {
                { "Spacing", "Layout", UIPropKind::Float,
                  [](const UIElement& e) { return FormatFloat(static_cast<const UIStackBox&>(e).Spacing); },
                  [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIStackBox&>(e).Spacing); } }
            };
        };
        RegisterType({ "VStack", "Element", []() -> Ref<UIElement> { return CreateRef<UIStackBox>(UIOrientation::Vertical, 6.0f); }, stackProps() });
        RegisterType({ "HStack", "Element", []() -> Ref<UIElement> { return CreateRef<UIStackBox>(UIOrientation::Horizontal, 6.0f); }, stackProps() });

        Register<UIGrid>("Grid", "Element", {
            { "Columns", "Grid", UIPropKind::String,
              [](const UIElement& e) { return FormatGridLengths(static_cast<const UIGrid&>(e).ColumnDefs); },
              [](UIElement& e, std::string_view v) { return ParseGridLengths(v, static_cast<UIGrid&>(e).ColumnDefs); } },
            { "Rows", "Grid", UIPropKind::String,
              [](const UIElement& e) { return FormatGridLengths(static_cast<const UIGrid&>(e).RowDefs); },
              [](UIElement& e, std::string_view v) { return ParseGridLengths(v, static_cast<UIGrid&>(e).RowDefs); } },
            { "Gap", "Grid", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIGrid&>(e).ColumnSpacing); },
              [](UIElement& e, std::string_view v) {
                  float g = 0.0f;
                  if (!ParseFloat(v, g)) return false;
                  auto& grid = static_cast<UIGrid&>(e);
                  grid.ColumnSpacing = g;
                  grid.RowSpacing = g;
                  return true;
              } },
            { "AutoFlow", "Grid", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIGrid&>(e).AutoFlow ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIGrid&>(e).AutoFlow); } }
        });

        Register<UIDockPanel>("DockPanel", "Element", {
            { "LastChildFill", "Layout", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIDockPanel&>(e).LastChildFill ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIDockPanel&>(e).LastChildFill); } },
            { "Spacing", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIDockPanel&>(e).Spacing); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIDockPanel&>(e).Spacing); } }
        });

        Register<UICanvas>("Canvas", "Element");
        Register<UIOverlayBox>("Overlay", "Element");
        Register<UIScaleBox>("ScaleBox", "Element", {
            { "AutoScale", "Layout", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIScaleBox&>(e).AutoScale ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIScaleBox&>(e).AutoScale); } },
            { "Scale", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIScaleBox&>(e).ScaleMultiplier); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIScaleBox&>(e).ScaleMultiplier); } },
            { "ReferenceSize", "Layout", UIPropKind::String,
              [](const UIElement& e) {
                  const UIVec2 r = static_cast<const UIScaleBox&>(e).ReferenceSize;
                  return FormatFloat(r.x) + ", " + FormatFloat(r.y);
              },
              [](UIElement& e, std::string_view v) {
                  const auto parts = Split(v, ',');
                  if (parts.size() != 2) return false;
                  UIVec2 r{};
                  if (!ParseFloat(parts[0], r.x) || !ParseFloat(parts[1], r.y)) return false;
                  static_cast<UIScaleBox&>(e).ReferenceSize = r;
                  return true;
              } }
        });
        Register<UIWrapBox>("WrapBox", "Element");
        Register<UIScrollView>("ScrollView", "Element");
        Register<UISpacer>("Spacer", "Element");

        // Widgets
        Register<UILabel>("Label", "Element", {
            { "Text", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UILabel&>(e).Text; },
              [](UIElement& e, std::string_view v) { static_cast<UILabel&>(e).Text = std::string(v); return true; } },
            { "FontSize", "Style", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UILabel&>(e).FontSizeOverride); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UILabel&>(e).FontSizeOverride); } },
            { "WordWrap", "Content", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UILabel&>(e).WordWrap ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UILabel&>(e).WordWrap); } }
        });

        Register<UIButton>("Button", "Element", {
            { "Text", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIButton&>(e).GetText(); },
              [](UIElement& e, std::string_view v) { static_cast<UIButton&>(e).SetText(std::string(v)); return true; } },
            { "Icon", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIButton&>(e).Icon; },
              [](UIElement& e, std::string_view v) { static_cast<UIButton&>(e).Icon = std::string(v); return true; } },
            { "IconSize", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIButton&>(e).IconSize); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIButton&>(e).IconSize); } },
            { "AutoIcon", "Content", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIButton&>(e).AutoIcon ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIButton&>(e).AutoIcon); } }
        });

        Register<UICheckBox>("CheckBox", "Element", {
            { "Label", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UICheckBox&>(e).Label; },
              [](UIElement& e, std::string_view v) { static_cast<UICheckBox&>(e).Label = std::string(v); return true; } },
            { "Checked", "Value", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UICheckBox&>(e).Checked ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UICheckBox&>(e).Checked); } },
            { "Accent", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& cb = static_cast<const UICheckBox&>(e);
                  return cb.UseCustomAccent ? FormatHexColor(cb.AccentColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& cb = static_cast<UICheckBox&>(e);
                  if (Trim(v).empty()) { cb.UseCustomAccent = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  cb.AccentColor = c;
                  cb.UseCustomAccent = true;
                  return true;
              } }
        });

        Register<UIToggleSwitch>("ToggleSwitch", "Element", {
            { "Label", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIToggleSwitch&>(e).GetLabel(); },
              [](UIElement& e, std::string_view v) { static_cast<UIToggleSwitch&>(e).SetLabel(std::string(v)); return true; } },
            { "Checked", "Value", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIToggleSwitch&>(e).IsChecked() ? "true" : "false"; },
              [](UIElement& e, std::string_view v) {
                  bool c = false;
                  if (!ParseBool(v, c)) return false;
                  auto& ts = static_cast<UIToggleSwitch&>(e);
                  ts.SetChecked(c);
                  ts.SnapAnimation();
                  return true;
              } },
            { "OnColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& ts = static_cast<const UIToggleSwitch&>(e);
                  return ts.UseCustomOnColor ? FormatHexColor(ts.OnColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& ts = static_cast<UIToggleSwitch&>(e);
                  if (Trim(v).empty()) { ts.UseCustomOnColor = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  ts.OnColor = c;
                  ts.UseCustomOnColor = true;
                  return true;
              } },
            { "OffColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& ts = static_cast<const UIToggleSwitch&>(e);
                  return ts.UseCustomOffColor ? FormatHexColor(ts.OffColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& ts = static_cast<UIToggleSwitch&>(e);
                  if (Trim(v).empty()) { ts.UseCustomOffColor = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  ts.OffColor = c;
                  ts.UseCustomOffColor = true;
                  return true;
              } },
            { "KnobColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& ts = static_cast<const UIToggleSwitch&>(e);
                  return ts.UseCustomKnobColor ? FormatHexColor(ts.KnobColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& ts = static_cast<UIToggleSwitch&>(e);
                  if (Trim(v).empty()) { ts.UseCustomKnobColor = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  ts.KnobColor = c;
                  ts.UseCustomKnobColor = true;
                  return true;
              } },
            { "TrackRadius", "Style", UIPropKind::Float,
              [](const UIElement& e) {
                  const float r = static_cast<const UIToggleSwitch&>(e).TrackRadius;
                  return r >= 0.0f ? FormatFloat(r) : std::string();
              },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIToggleSwitch&>(e).TrackRadius); } },
            { "ShowStateText", "Content", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIToggleSwitch&>(e).ShowStateText ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIToggleSwitch&>(e).ShowStateText); } }
        });

        Register<UISlider>("Slider", "Element", {
            { "Value", "Value", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UISlider&>(e).Value); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UISlider&>(e).Value); } },
            { "Min", "Value", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UISlider&>(e).Min); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UISlider&>(e).Min); } },
            { "Max", "Value", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UISlider&>(e).Max); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UISlider&>(e).Max); } },
            { "ShowValue", "Content", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UISlider&>(e).ShowValue ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UISlider&>(e).ShowValue); } },
            { "Format", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UISlider&>(e).Format; },
              [](UIElement& e, std::string_view v) { static_cast<UISlider&>(e).Format = std::string(v); return true; } },
            { "Accent", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& s = static_cast<const UISlider&>(e);
                  return s.UseCustomAccent ? FormatHexColor(s.AccentColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& s = static_cast<UISlider&>(e);
                  if (Trim(v).empty()) { s.UseCustomAccent = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  s.AccentColor = c;
                  s.UseCustomAccent = true;
                  return true;
              } },
            { "TrackColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& s = static_cast<const UISlider&>(e);
                  return s.UseCustomTrack ? FormatHexColor(s.TrackColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& s = static_cast<UISlider&>(e);
                  if (Trim(v).empty()) { s.UseCustomTrack = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  s.TrackColor = c;
                  s.UseCustomTrack = true;
                  return true;
              } },
            { "ThumbColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& s = static_cast<const UISlider&>(e);
                  return s.UseCustomThumb ? FormatHexColor(s.ThumbColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& s = static_cast<UISlider&>(e);
                  if (Trim(v).empty()) { s.UseCustomThumb = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  s.ThumbColor = c;
                  s.UseCustomThumb = true;
                  return true;
              } },
            { "TrackHeight", "Style", UIPropKind::Float,
              [](const UIElement& e) {
                  const float h = static_cast<const UISlider&>(e).TrackHeight;
                  return h > 0.0f ? FormatFloat(h) : std::string();
              },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UISlider&>(e).TrackHeight); } },
            { "ThumbSize", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const UIVec2& sz = static_cast<const UISlider&>(e).ThumbSize;
                  return (sz.x > 0.0f || sz.y > 0.0f) ? FormatVec2(sz) : std::string();
              },
              [](UIElement& e, std::string_view v) { return ParseVec2(v, static_cast<UISlider&>(e).ThumbSize); } },
            { "ThumbRadius", "Style", UIPropKind::Float,
              [](const UIElement& e) {
                  const float r = static_cast<const UISlider&>(e).ThumbRadius;
                  return r >= 0.0f ? FormatFloat(r) : std::string();
              },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UISlider&>(e).ThumbRadius); } }
        });

        Register<UIDragScalar>("DragScalar", "Element", {
            { "Value", "Value", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIDragScalar&>(e).Value); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIDragScalar&>(e).Value); } },
            { "Prefix", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIDragScalar&>(e).Prefix; },
              [](UIElement& e, std::string_view v) { static_cast<UIDragScalar&>(e).Prefix = std::string(v); return true; } }
        });

        Register<UITextInput>("TextInput", "Element", {
            { "Text", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UITextInput&>(e).Text; },
              [](UIElement& e, std::string_view v) { static_cast<UITextInput&>(e).Text = std::string(v); return true; } },
            { "Placeholder", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UITextInput&>(e).Placeholder; },
              [](UIElement& e, std::string_view v) { static_cast<UITextInput&>(e).Placeholder = std::string(v); return true; } },
            { "ReadOnly", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UITextInput&>(e).ReadOnly ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UITextInput&>(e).ReadOnly); } }
        });

        Register<UIProgressBar>("ProgressBar", "Element", {
            { "Progress", "Value", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIProgressBar&>(e).GetFraction()); },
              [](UIElement& e, std::string_view v) {
                  float f = 0.0f;
                  if (!ParseFloat(v, f)) return false;
                  static_cast<UIProgressBar&>(e).SetFraction(f);
                  return true;
              } },
            { "Text", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIProgressBar&>(e).GetOverlayText(); },
              [](UIElement& e, std::string_view v) { static_cast<UIProgressBar&>(e).SetOverlayText(std::string(v)); return true; } },
            { "ShowPercent", "Content", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIProgressBar&>(e).ShowPercentage ? "true" : "false"; },
              [](UIElement& e, std::string_view v) {
                  bool b = true;
                  if (!ParseBool(v, b)) return false;
                  static_cast<UIProgressBar&>(e).SetShowPercentage(b);
                  return true;
              } },
            { "FillColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& pb = static_cast<const UIProgressBar&>(e);
                  return pb.UseCustomFill ? FormatHexColor(pb.FillColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& pb = static_cast<UIProgressBar&>(e);
                  if (Trim(v).empty()) { pb.UseCustomFill = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  pb.FillColor = c;
                  pb.UseCustomFill = true;
                  return true;
              } },
            { "FillBottom", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& pb = static_cast<const UIProgressBar&>(e);
                  return pb.UseGradientFill ? FormatHexColor(pb.FillColorBottom) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& pb = static_cast<UIProgressBar&>(e);
                  if (Trim(v).empty()) { pb.UseGradientFill = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  pb.FillColorBottom = c;
                  pb.UseCustomFill = true;
                  pb.UseGradientFill = true;
                  return true;
              } }
        });

        Register<UISeparator>("Separator", "Element");

        RegisterType({ "Box", "Element", []() -> Ref<UIElement> {
            auto e = CreateRef<UIElement>();
            e->StyleClass = "Surface";
            e->DrawBackground = true;
            return e;
        }, {} });

        RegisterType({ "Badge", "Element", []() -> Ref<UIElement> { return CreateRef<UIBadge>(""); }, {
            { "Text", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIBadge&>(e).GetText(); },
              [](UIElement& e, std::string_view v) { static_cast<UIBadge&>(e).SetText(std::string(v)); return true; } },
            { "Color", "Style", UIPropKind::String,
              [](const UIElement& e) { return FormatHexColor(static_cast<const UIBadge&>(e).BadgeColor); },
              [](UIElement& e, std::string_view v) { return ParseHexColor(v, static_cast<UIBadge&>(e).BadgeColor); } }
        } });

        Register<UIIcon>("Icon", "Element", {
            { "Glyph", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIIcon&>(e).Glyph; },
              [](UIElement& e, std::string_view v) { static_cast<UIIcon&>(e).Glyph = std::string(v); return true; } },
            { "Size", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIIcon&>(e).Size); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIIcon&>(e).Size); } },
            { "StrokeWidth", "Style", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIIcon&>(e).StrokeWidth); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIIcon&>(e).StrokeWidth); } },
            { "Color", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& ic = static_cast<const UIIcon&>(e);
                  return ic.UseCustomColor ? FormatHexColor(ic.Color) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& ic = static_cast<UIIcon&>(e);
                  if (Trim(v).empty()) { ic.UseCustomColor = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  ic.Color = c;
                  ic.UseCustomColor = true;
                  return true;
              } },
            { "SecondaryColor", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& ic = static_cast<const UIIcon&>(e);
                  return ic.UseSecondaryColor ? FormatHexColor(ic.SecondaryColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& ic = static_cast<UIIcon&>(e);
                  if (Trim(v).empty()) { ic.UseSecondaryColor = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  ic.SecondaryColor = c;
                  ic.UseSecondaryColor = true;
                  return true;
              } }
        });

        Register<UIImage>("Image", "Element", {
            { "Src", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIImage&>(e).GetSource(); },
              [](UIElement& e, std::string_view v) { static_cast<UIImage&>(e).SetSource(std::string(Trim(v))); return true; } },
            { "Stretch", "Layout", UIPropKind::String,
              [](const UIElement& e) {
                  switch (static_cast<const UIImage&>(e).Stretch)
                  {
                  case UIImageStretch::Fill:          return std::string("Fill");
                  case UIImageStretch::Uniform:       return std::string("Uniform");
                  case UIImageStretch::UniformToFill: return std::string("UniformToFill");
                  case UIImageStretch::None:          return std::string("None");
                  }
                  return std::string("Uniform");
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  auto& img = static_cast<UIImage&>(e);
                  if (v == "Fill") { img.Stretch = UIImageStretch::Fill; return true; }
                  if (v == "Uniform" || v == "Contain") { img.Stretch = UIImageStretch::Uniform; return true; }
                  if (v == "UniformToFill" || v == "Cover") { img.Stretch = UIImageStretch::UniformToFill; return true; }
                  if (v == "None") { img.Stretch = UIImageStretch::None; return true; }
                  return false;
              } },
            { "Tint", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const UIColor& t = static_cast<const UIImage&>(e).Tint;
                  if (t.r == 1.0f && t.g == 1.0f && t.b == 1.0f && t.a == 1.0f) return std::string();
                  return FormatHexColor(t);
              },
              [](UIElement& e, std::string_view v) {
                  auto& img = static_cast<UIImage&>(e);
                  if (Trim(v).empty()) { img.Tint = { 1.0f, 1.0f, 1.0f, 1.0f }; return true; }
                  return ParseHexColor(v, img.Tint);
              } },
            { "AspectRatio", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIImage&>(e).AspectRatio); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIImage&>(e).AspectRatio); } },
            { "Region", "Content", UIPropKind::String,
              [](const UIElement& e) { return FormatRegion(static_cast<const UIImage&>(e).Region); },
              [](UIElement& e, std::string_view v) { return ParseRegion(v, static_cast<UIImage&>(e).Region); } },
            { "Slice", "Layout", UIPropKind::Thickness,
              [](const UIElement& e) { return FormatThickness(static_cast<const UIImage&>(e).Slice); },
              [](UIElement& e, std::string_view v) { return ParseThickness(v, static_cast<UIImage&>(e).Slice); } },
            { "Filter", "Style", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIImage&>(e).Nearest ? std::string("Nearest") : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseFilter(v, static_cast<UIImage&>(e).Nearest); } }
        });

        Register<UIPath>("Path", "Element", {
            { "Data", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIPath&>(e).GetData(); },
              [](UIElement& e, std::string_view v) { static_cast<UIPath&>(e).SetData(std::string(v)); return true; } },
            { "ViewBox", "Layout", UIPropKind::String,
              [](const UIElement& e) {
                  const glm::vec4& vb = static_cast<const UIPath&>(e).ViewBox;
                  return FormatFloat(vb.x) + ", " + FormatFloat(vb.y) + ", " + FormatFloat(vb.z) + ", " + FormatFloat(vb.w);
              },
              [](UIElement& e, std::string_view v) {
                  const auto parts = Split(v, ',');
                  if (parts.size() != 4) return false;
                  glm::vec4 vb{};
                  if (!ParseFloat(parts[0], vb.x) || !ParseFloat(parts[1], vb.y) ||
                      !ParseFloat(parts[2], vb.z) || !ParseFloat(parts[3], vb.w)) return false;
                  static_cast<UIPath&>(e).ViewBox = vb;
                  return true;
              } },
            { "Stroke", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& p = static_cast<const UIPath&>(e);
                  return p.UseCustomStroke ? FormatHexColor(p.StrokeColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& p = static_cast<UIPath&>(e);
                  if (Trim(v).empty()) { p.UseCustomStroke = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  p.StrokeColor = c;
                  p.UseCustomStroke = true;
                  return true;
              } },
            { "StrokeWidth", "Style", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIPath&>(e).StrokeWidth); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIPath&>(e).StrokeWidth); } },
            { "Fill", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& p = static_cast<const UIPath&>(e);
                  return p.UseFill ? FormatHexColor(p.FillColor) : std::string();
              },
              [](UIElement& e, std::string_view v) {
                  auto& p = static_cast<UIPath&>(e);
                  if (Trim(v).empty()) { p.UseFill = false; return true; }
                  UIColor c{};
                  if (!ParseHexColor(v, c)) return false;
                  p.FillColor = c;
                  p.UseFill = true;
                  return true;
              } },
            { "FillRule", "Style", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIPath&>(e).EvenOdd ? std::string("EvenOdd") : std::string(); },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  if (v == "EvenOdd" || v == "evenodd") { static_cast<UIPath&>(e).EvenOdd = true; return true; }
                  if (v == "NonZero" || v == "nonzero" || v.empty()) { static_cast<UIPath&>(e).EvenOdd = false; return true; }
                  return false;
              } },
            { "Size", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIPath&>(e).Size); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIPath&>(e).Size); } }
        });

        Register<UIVideo>("Video", "Element", {
            { "Src", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIVideo&>(e).GetSource(); },
              [](UIElement& e, std::string_view v) { static_cast<UIVideo&>(e).SetSource(std::string(Trim(v))); return true; } },
            { "Poster", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIVideo&>(e).GetPoster(); },
              [](UIElement& e, std::string_view v) { static_cast<UIVideo&>(e).SetPoster(std::string(Trim(v))); return true; } },
            { "Loop", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIVideo&>(e).Loop ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIVideo&>(e).Loop); } },
            { "Playing", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIVideo&>(e).Playing ? "true" : "false"; },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIVideo&>(e).Playing); } },
            { "Tint", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const UIColor& t = static_cast<const UIVideo&>(e).Tint;
                  if (t.r == 1.0f && t.g == 1.0f && t.b == 1.0f && t.a == 1.0f) return std::string();
                  return FormatHexColor(t);
              },
              [](UIElement& e, std::string_view v) {
                  auto& vid = static_cast<UIVideo&>(e);
                  if (Trim(v).empty()) { vid.Tint = { 1, 1, 1, 1 }; return true; }
                  return ParseHexColor(v, vid.Tint);
              } },
            { "AmbientFallback", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIVideo&>(e).AmbientSmokeFallback ? std::string() : std::string("false"); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIVideo&>(e).AmbientSmokeFallback); } }
        });

        Register<UILottie>("Lottie", "Element", {
            { "Src", "Content", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UILottie&>(e).GetSource(); },
              [](UIElement& e, std::string_view v) { static_cast<UILottie&>(e).SetSource(std::string(Trim(v))); return true; } },
            { "Playing", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UILottie&>(e).Playing ? std::string() : std::string("false"); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UILottie&>(e).Playing); } },
            { "Loop", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UILottie&>(e).Loop ? std::string() : std::string("false"); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UILottie&>(e).Loop); } },
            { "AutoReverse", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UILottie&>(e).AutoReverse ? std::string("true") : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UILottie&>(e).AutoReverse); } },
            { "Speed", "Behavior", UIPropKind::Float,
              [](const UIElement& e) {
                  const float s = static_cast<const UILottie&>(e).Speed;
                  return s == 1.0f ? std::string() : FormatFloat(s);
              },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UILottie&>(e).Speed); } },
            { "Progress", "Behavior", UIPropKind::Float,
              [](const UIElement& e) {
                  const float p = static_cast<const UILottie&>(e).GetProgress();
                  return p <= 0.0f ? std::string() : FormatFloat(p);
              },
              [](UIElement& e, std::string_view v) {
                  float p = 0.0f;
                  if (!ParseFloat(v, p)) return false;
                  static_cast<UILottie&>(e).SetProgress(p);
                  return true;
              } },
            { "RenderResolution", "Rendering", UIPropKind::Int,
              [](const UIElement& e) {
                  const uint32_t r = static_cast<const UILottie&>(e).RenderResolution;
                  return r == 256u ? std::string() : std::to_string(r);
              },
              [](UIElement& e, std::string_view v) {
                  uint32_t r = 256u;
                  if (!ParseUInt(v, r) || r == 0u) return false;
                  static_cast<UILottie&>(e).RenderResolution = r;
                  return true;
              } },
            { "Stretch", "Layout", UIPropKind::String,
              [](const UIElement& e) {
                  switch (static_cast<const UILottie&>(e).Stretch)
                  {
                  case UIImageStretch::Fill:          return std::string("Fill");
                  case UIImageStretch::Uniform:       return std::string("Uniform");
                  case UIImageStretch::UniformToFill: return std::string("UniformToFill");
                  case UIImageStretch::None:          return std::string("None");
                  }
                  return std::string("Uniform");
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  auto& l = static_cast<UILottie&>(e);
                  if (v == "Fill") { l.Stretch = UIImageStretch::Fill; return true; }
                  if (v == "Uniform" || v == "Contain") { l.Stretch = UIImageStretch::Uniform; return true; }
                  if (v == "UniformToFill" || v == "Cover") { l.Stretch = UIImageStretch::UniformToFill; return true; }
                  if (v == "None") { l.Stretch = UIImageStretch::None; return true; }
                  return false;
              } },
            { "Tint", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const UIColor& t = static_cast<const UILottie&>(e).Tint;
                  if (t.r == 1.0f && t.g == 1.0f && t.b == 1.0f && t.a == 1.0f) return std::string();
                  return FormatHexColor(t);
              },
              [](UIElement& e, std::string_view v) {
                  auto& l = static_cast<UILottie&>(e);
                  if (Trim(v).empty()) { l.Tint = { 1, 1, 1, 1 }; return true; }
                  return ParseHexColor(v, l.Tint);
              } },
            { "Radius", "Style", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& r = static_cast<const UILottie&>(e).CornerRadius;
                  if (r.TopLeft == 0.0f && r.TopRight == 0.0f && r.BottomRight == 0.0f && r.BottomLeft == 0.0f)
                      return std::string();
                  return FormatCornerRadius(r);
              },
              [](UIElement& e, std::string_view v) { return ParseCornerRadius(v, static_cast<UILottie&>(e).CornerRadius); } }
        });

        Register<UIItemsRepeater>("ItemsRepeater", "Element", {
            { "ItemsSource", "Data", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIItemsRepeater&>(e).ItemsSource; },
              [](UIElement& e, std::string_view v) {
                  auto& r = static_cast<UIItemsRepeater&>(e);
                  r.ItemsSource = std::string(Trim(v));
                  r.InvalidateItems();
                  return true;
              } },
            { "ItemTemplate", "Data", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIItemsRepeater&>(e).ItemTemplateXml; },
              [](UIElement& e, std::string_view v) {
                  auto& r = static_cast<UIItemsRepeater&>(e);
                  r.ItemTemplateXml = std::string(v);
                  r.InvalidateItems();
                  return true;
              } },
            { "Orientation", "Layout", UIPropKind::String,
              [](const UIElement& e) {
                  return static_cast<const UIItemsRepeater&>(e).Orientation == UIOrientation::Horizontal ? "Horizontal" : "Vertical";
              },
              [](UIElement& e, std::string_view v) {
                  v = Trim(v);
                  auto& r = static_cast<UIItemsRepeater&>(e);
                  if (v == "Horizontal") { r.Orientation = UIOrientation::Horizontal; return true; }
                  if (v == "Vertical") { r.Orientation = UIOrientation::Vertical; return true; }
                  return false;
              } },
            { "Spacing", "Layout", UIPropKind::Float,
              [](const UIElement& e) { return FormatFloat(static_cast<const UIItemsRepeater&>(e).Spacing); },
              [](UIElement& e, std::string_view v) { return ParseFloat(v, static_cast<UIItemsRepeater&>(e).Spacing); } },
            { "Columns", "Layout", UIPropKind::Int,
              [](const UIElement& e) { return std::to_string(static_cast<const UIItemsRepeater&>(e).Columns); },
              [](UIElement& e, std::string_view v) {
                  uint32_t c = 1;
                  if (!ParseUInt(v, c) || c == 0) return false;
                  static_cast<UIItemsRepeater&>(e).Columns = static_cast<int>(c);
                  return true;
              } },
            { "Selectable", "Behavior", UIPropKind::Bool,
              [](const UIElement& e) { return static_cast<const UIItemsRepeater&>(e).Selectable ? std::string("true") : std::string(); },
              [](UIElement& e, std::string_view v) { return ParseBool(v, static_cast<UIItemsRepeater&>(e).Selectable); } },
            { "SelectedPrefix", "Data", UIPropKind::String,
              [](const UIElement& e) {
                  const auto& r = static_cast<const UIItemsRepeater&>(e);
                  return r.SelectedPrefix != "Selected" ? r.SelectedPrefix : std::string();
              },
              [](UIElement& e, std::string_view v) { static_cast<UIItemsRepeater&>(e).SelectedPrefix = std::string(Trim(v)); return true; } },
            { "SelectionCommand", "Events", UIPropKind::String,
              [](const UIElement& e) { return static_cast<const UIItemsRepeater&>(e).SelectionCommand; },
              [](UIElement& e, std::string_view v) { static_cast<UIItemsRepeater&>(e).SelectionCommand = std::string(Trim(v)); return true; } }
        });
    }
}

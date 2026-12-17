#include "NoxUI/Core/UITheme.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include <yaml-cpp/yaml.h>

#include "NoxUI/Core/UILog.h"

namespace NoxUI
{
    namespace
    {
        float LerpF(float a, float b, float t) { return a + (b - a) * t; }

        bool ParseHexColor(std::string_view hex, UIColor& out)
        {
            if (hex.empty() || hex[0] != '#')
                return false;
            hex.remove_prefix(1);
            if (hex.size() != 6 && hex.size() != 8)
                return false;

            auto byteAt = [&](size_t idx, uint8_t& outByte) -> bool
            {
                auto hexVal = [](char c) -> int
                {
                    if (c >= '0' && c <= '9') return c - '0';
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
                    return -1;
                };
                int hi = hexVal(hex[idx]);
                int lo = hexVal(hex[idx + 1]);
                if (hi < 0 || lo < 0) return false;
                outByte = static_cast<uint8_t>((hi << 4) | lo);
                return true;
            };

            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (!byteAt(0, r) || !byteAt(2, g) || !byteAt(4, b))
                return false;
            if (hex.size() == 8 && !byteAt(6, a))
                return false;

            out.r = static_cast<float>(r) / 255.0f;
            out.g = static_cast<float>(g) / 255.0f;
            out.b = static_cast<float>(b) / 255.0f;
            out.a = static_cast<float>(a) / 255.0f;
            return true;
        }

        UIColor ReadColorNode(const YAML::Node& node, const UITheme& theme, const UIColor& fallback)
        {
            if (!node)
                return fallback;
            if (node.IsScalar())
            {
                const std::string s = node.as<std::string>();
                if (!s.empty() && s[0] == '$')
                    return theme.GetToken(std::string_view(s).substr(1), fallback);
                UIColor hexColor{};
                if (ParseHexColor(s, hexColor))
                    return hexColor;
            }
            if (node.IsSequence() && (node.size() == 3 || node.size() == 4))
            {
                UIColor c(1.0f);
                c.r = node[0].as<float>(1.0f);
                c.g = node[1].as<float>(1.0f);
                c.b = node[2].as<float>(1.0f);
                c.a = node.size() == 4 ? node[3].as<float>(1.0f) : 1.0f;
                return c;
            }
            return fallback;
        }

        UICornerRadius ReadCornerRadius(const YAML::Node& node, const UICornerRadius& fallback)
        {
            if (!node)
                return fallback;
            if (node.IsScalar())
                return UICornerRadius::All(node.as<float>(fallback.TopLeft));
            if (node.IsSequence() && node.size() == 4)
            {
                return {
                    node[0].as<float>(0.0f),
                    node[1].as<float>(0.0f),
                    node[2].as<float>(0.0f),
                    node[3].as<float>(0.0f)
                };
            }
            return fallback;
        }

        UIThickness ReadThickness(const YAML::Node& node, const UIThickness& fallback)
        {
            if (!node)
                return fallback;
            if (node.IsScalar())
                return UIThickness::All(node.as<float>(fallback.Left));
            if (node.IsSequence() && node.size() == 1) // ([8]: as 8)
                return UIThickness::All(node[0].as<float>(fallback.Left));
            if (node.IsSequence() && node.size() == 2)
                return UIThickness::Symmetric(node[0].as<float>(0.0f), node[1].as<float>(0.0f));
            if (node.IsSequence() && node.size() == 4)
            {
                return {
                    node[0].as<float>(0.0f),
                    node[1].as<float>(0.0f),
                    node[2].as<float>(0.0f),
                    node[3].as<float>(0.0f)
                };
            }
            return fallback;
        }

        UIAlignment ReadAlign(std::string_view v, UIAlignment fallback)
        {
            if (v == "start" || v == "left" || v == "top") return UIAlignment::Start;
            if (v == "center" || v == "centre" || v == "middle") return UIAlignment::Center;
            if (v == "end" || v == "right" || v == "bottom") return UIAlignment::End;
            return fallback;
        }

        // A metric's name as written in either syntax: `label_width` (YAML) and `--label-width` (CSS) are the same one.
        std::string MetricName(std::string_view name)
        {
            while (!name.empty() && name.front() == '-')
                name.remove_prefix(1);
            std::string out(name);
            for (char& c : out)
                if (c == '-')
                    c = '_';
            return out;
        }

        // The layout keys stay the same in every state (a hover never moves anything): copied back after the state rules.
        void CopyLayoutKeys(const UIStyleBox& from, UIStyleBox& to)
        {
            to.Height = from.Height;
            to.MinHeight = from.MinHeight;
            to.Width = from.Width;
            to.MinWidth = from.MinWidth;
            to.MaxWidth = from.MaxWidth;
            to.AlignSelf = from.AlignSelf;
            to.Gap = from.Gap;
            to.DividerColor = from.DividerColor;
            to.Metrics = from.Metrics;
        }

        void SetMetric(std::vector<std::pair<std::string, float>>& metrics, std::string name, float value)
        {
            for (auto& m : metrics)
            {
                if (m.first == name)
                {
                    m.second = value;
                    return;
                }
            }
            metrics.emplace_back(std::move(name), value);
        }

        // The layout keys (height, min_height, width, min_width, max_width, gap, align_self, divider, metrics) of a YAML style node.
        template <typename SetF, typename SetA, typename SetC, typename SetM>
        void ReadLayoutKeys(const YAML::Node& node, const UITheme& theme, SetF setFloat, SetA setAlign, SetC setDivider, SetM setMetric)
        {
            for (const char* key : { "height", "min_height", "width", "min_width", "max_width", "gap" })
                if (node[key])
                    setFloat(std::string_view(key), node[key].as<float>(0.0f));
            if (node["align_self"])
                setAlign(ReadAlign(node["align_self"].as<std::string>(std::string()), UIAlignment::Start));
            if (node["divider"])
                setDivider(ReadColorNode(node["divider"], theme, UIColor(0.0f)));
            if (node["metrics"] && node["metrics"].IsMap())
                for (const auto& kv : node["metrics"])
                    setMetric(MetricName(kv.first.as<std::string>(std::string())), kv.second.as<float>(0.0f));
        }

        void ApplyStyleNode(const YAML::Node& node, const UITheme& theme, UIStyleBox& style)
        {
            if (!node || !node.IsMap())
                return;
            if (node["fill"])
            {
                style.FillColor = ReadColorNode(node["fill"], theme, style.FillColor);
                if (!node["fill_bottom"])
                    style.FillColorBottom = style.FillColor;
            }
            if (node["fill_bottom"])
            {
                style.FillColorBottom = ReadColorNode(node["fill_bottom"], theme, style.FillColorBottom);
                style.UseGradient = true;
            }
            if (node["gradient"])
                style.UseGradient = node["gradient"].as<bool>(style.UseGradient);
            if (node["border_color"])
                style.BorderColor = ReadColorNode(node["border_color"], theme, style.BorderColor);
            if (node["border_thickness"])
                style.BorderThickness = node["border_thickness"].as<float>(style.BorderThickness);
            if (node["shadow_color"])
                style.ShadowColor = ReadColorNode(node["shadow_color"], theme, style.ShadowColor);
            if (node["shadow_offset"] && node["shadow_offset"].IsSequence() && node["shadow_offset"].size() == 2)
                style.ShadowOffset = { node["shadow_offset"][0].as<float>(0.0f), node["shadow_offset"][1].as<float>(4.0f) };
            if (node["shadow_blur"])
                style.ShadowBlur = node["shadow_blur"].as<float>(style.ShadowBlur);
            if (node["corner_radius"])
                style.CornerRadius = ReadCornerRadius(node["corner_radius"], style.CornerRadius);
            if (node["padding"])
                style.Padding = ReadThickness(node["padding"], style.Padding);
            if (node["text_color"])
                style.TextColor = ReadColorNode(node["text_color"], theme, style.TextColor);
            if (node["font_size"])
                style.FontSize = node["font_size"].as<float>(style.FontSize);
            if (node["font"])
                style.Font = node["font"].as<std::string>(style.Font);
            if (node["child_variant"])
                style.ChildVariant = node["child_variant"].as<std::string>(style.ChildVariant);
            if (node["transition_ms"])
                style.TransitionSeconds = std::max(0.0f, node["transition_ms"].as<float>(100.0f) / 1000.0f);
            ReadLayoutKeys(node, theme,
                [&style](std::string_view key, float v)
                {
                    if (key == "height") style.Height = v;
                    else if (key == "min_height") style.MinHeight = v;
                    else if (key == "width") style.Width = v;
                    else if (key == "min_width") style.MinWidth = v;
                    else if (key == "max_width") style.MaxWidth = v;
                    else if (key == "gap") style.Gap = v;
                },
                [&style](UIAlignment a) { style.AlignSelf = a; }, [&style](const UIColor& c) { style.DividerColor = c; },
                [&style](std::string name, float v) { SetMetric(style.Metrics, std::move(name), v); });
        }

        UIStylePatch ReadStylePatch(const YAML::Node& node, const UITheme& theme)
        {
            UIStylePatch patch{};
            if (!node || !node.IsMap())
                return patch;
            if (node["fill"])
            {
                const UIColor c = ReadColorNode(node["fill"], theme, UIColor(1.0f));
                patch.FillColor = c;
                if (!node["fill_bottom"])
                    patch.FillColorBottom = c;
            }
            if (node["fill_bottom"])
            {
                patch.FillColorBottom = ReadColorNode(node["fill_bottom"], theme, UIColor(1.0f));
                patch.UseGradient = true;
            }
            if (node["gradient"])
                patch.UseGradient = node["gradient"].as<bool>(false);
            if (node["border_color"])
                patch.BorderColor = ReadColorNode(node["border_color"], theme, UIColor(1.0f));
            if (node["border_thickness"])
                patch.BorderThickness = node["border_thickness"].as<float>(0.0f);
            if (node["shadow_color"])
                patch.ShadowColor = ReadColorNode(node["shadow_color"], theme, UIColor(0.0f));
            if (node["shadow_offset"] && node["shadow_offset"].IsSequence() && node["shadow_offset"].size() == 2)
                patch.ShadowOffset = UIVec2{ node["shadow_offset"][0].as<float>(0.0f), node["shadow_offset"][1].as<float>(4.0f) };
            if (node["shadow_blur"])
                patch.ShadowBlur = node["shadow_blur"].as<float>(0.0f);
            if (node["corner_radius"])
                patch.CornerRadius = ReadCornerRadius(node["corner_radius"], UICornerRadius::All(0.0f));
            if (node["padding"])
                patch.Padding = ReadThickness(node["padding"], UIThickness::All(0.0f));
            if (node["text_color"])
                patch.TextColor = ReadColorNode(node["text_color"], theme, UIColor(1.0f));
            if (node["font_size"])
                patch.FontSize = node["font_size"].as<float>(18.0f);
            if (node["font"])
                patch.Font = node["font"].as<std::string>(std::string());
            if (node["child_variant"])
                patch.ChildVariant = node["child_variant"].as<std::string>(std::string());
            if (node["transition_ms"])
                patch.TransitionSeconds = std::max(0.0f, node["transition_ms"].as<float>(100.0f) / 1000.0f);
            ReadLayoutKeys(node, theme,
                [&patch](std::string_view key, float v)
                {
                    if (key == "height") patch.Height = v;
                    else if (key == "min_height") patch.MinHeight = v;
                    else if (key == "width") patch.Width = v;
                    else if (key == "min_width") patch.MinWidth = v;
                    else if (key == "max_width") patch.MaxWidth = v;
                    else if (key == "gap") patch.Gap = v;
                },
                [&patch](UIAlignment a) { patch.AlignSelf = a; }, [&patch](const UIColor& c) { patch.DividerColor = c; },
                [&patch](std::string name, float v) { SetMetric(patch.Metrics, std::move(name), v); });
            return patch;
        }
    }

    void UIStylePatch::ApplyTo(UIStyleBox& box, const UITheme* theme) const
    {
        if (!FillToken.empty() && theme)
        {
            const std::string_view tok = (!FillToken.empty() && FillToken[0] == '$') ? std::string_view(FillToken).substr(1) : std::string_view(FillToken);
            box.FillColor = theme->GetToken(tok, box.FillColor);
            if (!FillColorBottom)
                box.FillColorBottom = box.FillColor;
        }
        else if (FillColor)
        {
            box.FillColor = *FillColor;
            if (!FillColorBottom)
                box.FillColorBottom = *FillColor;
        }
        if (FillColorBottom)
        {
            box.FillColorBottom = *FillColorBottom;
            if (!UseGradient)
                box.UseGradient = true;
        }
        if (UseGradient)
            box.UseGradient = *UseGradient;

        if (!BorderToken.empty() && theme)
        {
            const std::string_view tok = (BorderToken[0] == '$') ? std::string_view(BorderToken).substr(1) : std::string_view(BorderToken);
            box.BorderColor = theme->GetToken(tok, box.BorderColor);
        }
        else if (BorderColor)
        {
            box.BorderColor = *BorderColor;
        }
        if (BorderThickness)
            box.BorderThickness = *BorderThickness;

        if (ShadowColor)
            box.ShadowColor = *ShadowColor;
        if (ShadowOffset)
            box.ShadowOffset = *ShadowOffset;
        if (ShadowBlur)
            box.ShadowBlur = *ShadowBlur;
        if (CornerRadius)
            box.CornerRadius = *CornerRadius;
        if (Padding)
            box.Padding = *Padding;

        if (!TextToken.empty() && theme)
        {
            const std::string_view tok = (TextToken[0] == '$') ? std::string_view(TextToken).substr(1) : std::string_view(TextToken);
            box.TextColor = theme->GetToken(tok, box.TextColor);
        }
        else if (TextColor)
        {
            box.TextColor = *TextColor;
        }
        if (FontSize)
            box.FontSize = *FontSize;
        if (Font)
            box.Font = *Font;
        if (ChildVariant)
            box.ChildVariant = *ChildVariant;
        if (TransitionSeconds)
            box.TransitionSeconds = *TransitionSeconds;
        if (Height) box.Height = *Height;
        if (MinHeight) box.MinHeight = *MinHeight;
        if (Width) box.Width = *Width;
        if (MinWidth) box.MinWidth = *MinWidth;
        if (MaxWidth) box.MaxWidth = *MaxWidth;
        if (Gap) box.Gap = *Gap;
        if (AlignSelf) box.AlignSelf = *AlignSelf;
        if (DividerColor) box.DividerColor = *DividerColor;
        for (const auto& m : Metrics)
            SetMetric(box.Metrics, m.first, m.second);
    }

    UIStyleBox UIStyleBox::Lerp(const UIStyleBox& a, const UIStyleBox& b, float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        UIStyleBox out = b;
        out.FillColor = glm::mix(a.FillColor, b.FillColor, t);
        out.FillColorBottom = glm::mix(a.FillColorBottom, b.FillColorBottom, t);
        out.BorderColor = glm::mix(a.BorderColor, b.BorderColor, t);
        out.ShadowColor = glm::mix(a.ShadowColor, b.ShadowColor, t);
        out.ShadowOffset = glm::mix(a.ShadowOffset, b.ShadowOffset, t);
        out.ShadowBlur = LerpF(a.ShadowBlur, b.ShadowBlur, t);
        out.BorderThickness = LerpF(a.BorderThickness, b.BorderThickness, t);
        out.CornerRadius = {
            LerpF(a.CornerRadius.TopLeft, b.CornerRadius.TopLeft, t),
            LerpF(a.CornerRadius.TopRight, b.CornerRadius.TopRight, t),
            LerpF(a.CornerRadius.BottomRight, b.CornerRadius.BottomRight, t),
            LerpF(a.CornerRadius.BottomLeft, b.CornerRadius.BottomLeft, t)
        };
        out.TextColor = glm::mix(a.TextColor, b.TextColor, t);
        out.FontSize = LerpF(a.FontSize, b.FontSize, t);
        return out;
    }

    Ref<UITheme> UITheme::CreateDefault()
    {
        Ref<UITheme> theme(new UITheme());

        theme->SetToken("Background",  { 0.063f, 0.075f, 0.106f, 1.00f });
        theme->SetToken("Surface0",    { 0.094f, 0.110f, 0.149f, 1.00f });
        theme->SetToken("Surface1",    { 0.125f, 0.145f, 0.200f, 1.00f });
        theme->SetToken("Surface2",    { 0.165f, 0.192f, 0.267f, 1.00f });
        theme->SetToken("Border",      { 0.200f, 0.235f, 0.322f, 1.00f });
        theme->SetToken("Accent",      { 0.259f, 0.529f, 0.961f, 1.00f });
        theme->SetToken("AccentHover", { 0.349f, 0.592f, 0.976f, 1.00f });
        theme->SetToken("OnAccent",    { 1.000f, 1.000f, 1.000f, 1.00f });
        theme->SetToken("Success",     { 0.235f, 0.678f, 0.482f, 1.00f });
        theme->SetToken("Warning",     { 0.851f, 0.616f, 0.224f, 1.00f });
        theme->SetToken("Danger",      { 0.835f, 0.310f, 0.333f, 1.00f });
        theme->SetToken("Text",        { 0.918f, 0.929f, 0.953f, 1.00f });
        theme->SetToken("TextMuted",   { 0.580f, 0.616f, 0.686f, 1.00f });

        UIStyleBox background{};
        background.FillColor = theme->GetToken("Background");
        background.FillColorBottom = background.FillColor;
        background.BorderThickness = 0.0f;
        background.ShadowBlur = 0.0f;
        background.CornerRadius = UICornerRadius::All(0.0f);
        background.Padding = UIThickness::All(0.0f);
        background.TextColor = theme->GetToken("Text");
        background.FontSize = 18.0f;
        theme->SetStyle("Background", background);

        UIStyleBox surface = background;
        surface.FillColor = theme->GetToken("Surface0");
        surface.FillColorBottom = surface.FillColor;
        theme->SetStyle("Surface", surface);
        theme->SetStyle("SettingsView", surface); // (a settings window: the surface; a theme can give it a child_variant)

        UIStyleBox panel{};
        panel.FillColor = theme->GetToken("Surface0");
        panel.FillColorBottom = panel.FillColor;
        panel.BorderColor = theme->GetToken("Border");
        panel.BorderThickness = 1.0f;
        panel.ShadowColor = { 0.0f, 0.0f, 0.0f, 0.25f };
        panel.ShadowOffset = { 0.0f, 3.0f };
        panel.ShadowBlur = 8.0f;
        panel.CornerRadius = UICornerRadius::All(3.0f);
        panel.Padding = UIThickness::All(10.0f);
        panel.TextColor = theme->GetToken("Text");
        panel.FontSize = 18.0f;
        theme->SetStyle("Panel", panel);
        theme->SetStyle("DockPanel", panel); // (docked and floating panels: UIDockSpace)

        UIStyleBox card{};
        card.FillColor = theme->GetToken("Surface1");
        card.FillColorBottom = card.FillColor;
        card.BorderColor = theme->GetToken("Border");
        card.BorderThickness = 1.0f;
        card.CornerRadius = UICornerRadius::All(4.0f);
        card.Padding = UIThickness::All(8.0f);
        card.TextColor = theme->GetToken("Text");
        card.FontSize = 18.0f;
        theme->SetStyle("Card", card);

        UIStyleBox topBar = panel;
        topBar.FillColor = theme->GetToken("Surface0");
        topBar.FillColorBottom = topBar.FillColor;
        topBar.CornerRadius = UICornerRadius::All(4.0f);
        topBar.ShadowBlur = 0.0f;
        topBar.Padding = UIThickness::Symmetric(14.0f, 10.0f);
        theme->SetStyle("TopBar", topBar);

        UIStyleBox label{};
        label.TextColor = theme->GetToken("Text");
        label.FontSize = 18.0f;
        theme->SetStyle("Label", label);

        UIStyleBox button{};
        button.FillColor = theme->GetToken("Surface1");
        button.FillColorBottom = button.FillColor;
        button.UseGradient = false;
        button.BorderColor = theme->GetToken("Border");
        button.BorderThickness = 1.0f;
        button.CornerRadius = UICornerRadius::All(3.0f);
        button.Padding = UIThickness::Symmetric(10.0f, 5.0f);
        button.TextColor = theme->GetToken("Text");
        button.FontSize = 18.0f;
        button.TransitionSeconds = 0.06f;
        theme->SetStyle("Button", button);

        UIStyleBox buttonHover = button;
        buttonHover.FillColor = theme->GetToken("Surface2");
        buttonHover.FillColorBottom = buttonHover.FillColor;
        buttonHover.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("Button:hover", buttonHover);

        UIStyleBox buttonPressed = button;
        buttonPressed.FillColor = { 0.165f, 0.306f, 0.549f, 1.0f };
        buttonPressed.FillColorBottom = buttonPressed.FillColor;
        buttonPressed.BorderColor = theme->GetToken("AccentHover");
        theme->SetStyle("Button:pressed", buttonPressed);

        UIStyleBox buttonDisabled = button;
        buttonDisabled.FillColor = { 0.086f, 0.102f, 0.141f, 1.0f };
        buttonDisabled.FillColorBottom = buttonDisabled.FillColor;
        buttonDisabled.BorderColor = { 0.153f, 0.176f, 0.239f, 1.0f };
        buttonDisabled.TextColor = theme->GetToken("TextMuted");
        theme->SetStyle("Button:disabled", buttonDisabled);

        UIStyleBox buttonPrimary = button;
        buttonPrimary.FillColor = theme->GetToken("Accent");
        buttonPrimary.FillColorBottom = buttonPrimary.FillColor;
        buttonPrimary.BorderColor = theme->GetToken("AccentHover");
        buttonPrimary.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        theme->SetStyle("Button.primary", buttonPrimary);

        UIStyleBox buttonPrimaryHover = buttonPrimary;
        buttonPrimaryHover.FillColor = theme->GetToken("AccentHover");
        buttonPrimaryHover.FillColorBottom = buttonPrimaryHover.FillColor;
        theme->SetStyle("Button.primary:hover", buttonPrimaryHover);

        UIStyleBox buttonPrimaryDisabled = buttonPrimary;
        buttonPrimaryDisabled.FillColor = { 0.137f, 0.208f, 0.329f, 1.0f };
        buttonPrimaryDisabled.FillColorBottom = buttonPrimaryDisabled.FillColor;
        buttonPrimaryDisabled.BorderColor = { 0.184f, 0.271f, 0.431f, 1.0f };
        buttonPrimaryDisabled.TextColor = { 0.604f, 0.659f, 0.761f, 1.0f };
        theme->SetStyle("Button.primary:disabled", buttonPrimaryDisabled);

        // A button that is on or picked (UISegmentedControl's selected segment): the accent look here; a theme can make it differ
        // from "primary" (an action button).
        theme->SetStyle("Button.on", buttonPrimary);
        theme->SetStyle("Button.on:hover", buttonPrimaryHover);
        theme->SetStyle("Button.on:disabled", buttonPrimaryDisabled);

        // Inputs & Controls (ImGui-style crisp 3px corners)
        UIStyleBox textInput{};
        textInput.FillColor = { 0.075f, 0.086f, 0.125f, 1.0f };
        textInput.FillColorBottom = textInput.FillColor;
        textInput.BorderColor = theme->GetToken("Border");
        textInput.BorderThickness = 1.0f;
        textInput.CornerRadius = UICornerRadius::All(3.0f);
        textInput.Padding = UIThickness::Symmetric(8.0f, 5.0f);
        textInput.TextColor = theme->GetToken("Text");
        textInput.FontSize = 18.0f;
        theme->SetStyle("TextInput", textInput);

        UIStyleBox textInputHover = textInput;
        textInputHover.BorderColor = theme->GetToken("AccentHover");
        theme->SetStyle("TextInput:hover", textInputHover);

        UIStyleBox textInputFocus = textInput;
        textInputFocus.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("TextInput:focus", textInputFocus);

        UIStyleBox checkBox = textInput;
        checkBox.Padding = UIThickness::All(0.0f);
        theme->SetStyle("CheckBox", checkBox);

        UIStyleBox checkBoxHover = checkBox;
        checkBoxHover.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("CheckBox:hover", checkBoxHover);

        UIStyleBox slider = textInput;
        slider.TextColor = theme->GetToken("TextMuted");
        slider.FontSize = 18.0f;
        theme->SetStyle("Slider", slider);

        UIStyleBox dragScalar = textInput;
        dragScalar.Padding = UIThickness::Symmetric(6.0f, 4.0f);
        dragScalar.FontSize = 18.0f;
        theme->SetStyle("DragScalar", dragScalar);

        UIStyleBox dragScalarHover = dragScalar;
        dragScalarHover.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("DragScalar:hover", dragScalarHover);

        UIStyleBox dragScalarFocus = dragScalar;
        dragScalarFocus.BorderColor = theme->GetToken("AccentHover");
        theme->SetStyle("DragScalar:focus", dragScalarFocus);

        UIStyleBox sectionHeader = button;
        sectionHeader.FillColor = theme->GetToken("Surface1");
        sectionHeader.FillColorBottom = sectionHeader.FillColor;
        sectionHeader.Padding = UIThickness::Symmetric(10.0f, 5.0f);
        theme->SetStyle("SectionHeader", sectionHeader);

        UIStyleBox sectionHeaderHover = sectionHeader;
        sectionHeaderHover.FillColor = theme->GetToken("Surface2");
        sectionHeaderHover.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("SectionHeader:hover", sectionHeaderHover);

        // A collapsible card (UICollapsibleCard): its title row (the section header's band), the title (chevron 5 px in, title 22 px
        // in), the rows under it and the "..." button.
        UIStyleBox cardHeaderRow = sectionHeader;
        cardHeaderRow.Padding = UIThickness::Symmetric(8.0f, 5.0f);
        cardHeaderRow.Gap = 4.0f;
        theme->SetStyle("CardHeaderRow", cardHeaderRow);
        UIStyleBox cardHeader = sectionHeader;
        cardHeader.Padding = { 5.0f, 2.0f, 8.0f, 2.0f };
        cardHeader.Gap = 9.0f;
        theme->SetStyle("CardHeader", cardHeader);
        UIStyleBox cardBody = panel;
        cardBody.Padding = UIThickness::All(8.0f);
        cardBody.Gap = 6.0f;
        theme->SetStyle("CardBody", cardBody);
        {
            UIStylePatch cardMore{};
            cardMore.Width = 24.0f;
            cardMore.Height = 22.0f;
            theme->SetRule(".CardMore", cardMore);
        }

        UIStyleBox treeView = panel;
        treeView.ShadowBlur = 0.0f;
        treeView.Padding = UIThickness::All(0.0f);
        treeView.CornerRadius = UICornerRadius::All(3.0f);
        theme->SetStyle("TreeView", treeView);

        UIStyleBox treeRow = button;
        treeRow.FillColor = { 0.0f, 0.0f, 0.0f, 0.0f };
        treeRow.FillColorBottom = treeRow.FillColor;
        treeRow.BorderThickness = 0.0f;
        treeRow.CornerRadius = UICornerRadius::All(2.0f);
        theme->SetStyle("TreeRow", treeRow);

        UIStyleBox treeRowHover = treeRow;
        treeRowHover.FillColor = theme->GetToken("Surface2");
        treeRowHover.FillColorBottom = treeRowHover.FillColor;
        theme->SetStyle("TreeRow:hover", treeRowHover);

        // ImGui-style Tabs (flat bottom, subtle top corners, clean neutral active tab)
        UIStyleBox tabBar{};
        tabBar.FillColor = theme->GetToken("Surface0");
        tabBar.FillColorBottom = tabBar.FillColor;
        tabBar.BorderColor = theme->GetToken("Border");
        tabBar.BorderThickness = 1.0f;
        tabBar.CornerRadius = UICornerRadius::All(0.0f);
        tabBar.Padding = { 6.0f, 4.0f, 6.0f, 0.0f };
        theme->SetStyle("TabBar", tabBar);

        UIStyleBox tab{};
        tab.FillColor = { 0.082f, 0.098f, 0.137f, 1.0f };
        tab.FillColorBottom = tab.FillColor;
        tab.BorderColor = { 0.0f, 0.0f, 0.0f, 0.0f };
        tab.BorderThickness = 1.0f;
        tab.CornerRadius = { 3.0f, 3.0f, 0.0f, 0.0f };
        tab.Padding = UIThickness::Symmetric(12.0f, 5.0f);
        tab.TextColor = theme->GetToken("TextMuted");
        tab.FontSize = 18.0f;
        tab.TransitionSeconds = 0.05f;
        theme->SetStyle("Tab", tab);

        UIStyleBox tabHover = tab;
        tabHover.FillColor = theme->GetToken("Surface1");
        tabHover.FillColorBottom = tabHover.FillColor;
        tabHover.TextColor = theme->GetToken("Text");
        theme->SetStyle("Tab:hover", tabHover);

        UIStyleBox tabActive = tab;
        tabActive.FillColor = { 0.165f, 0.286f, 0.459f, 1.0f };
        tabActive.FillColorBottom = tabActive.FillColor;
        tabActive.BorderColor = theme->GetToken("Accent");
        tabActive.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        theme->SetStyle("Tab.active", tabActive);

        // ImGui-style MenuBar & Dropdown Popups
        UIStyleBox menuBar{};
        menuBar.FillColor = theme->GetToken("Surface0");
        menuBar.FillColorBottom = menuBar.FillColor;
        menuBar.BorderColor = theme->GetToken("Border");
        menuBar.BorderThickness = 1.0f;
        menuBar.CornerRadius = UICornerRadius::All(0.0f);
        menuBar.Padding = UIThickness::Symmetric(6.0f, 2.0f);
        theme->SetStyle("MenuBar", menuBar);

        UIStyleBox menuTrigger{};
        menuTrigger.FillColor = { 0.0f, 0.0f, 0.0f, 0.0f };
        menuTrigger.FillColorBottom = menuTrigger.FillColor;
        menuTrigger.BorderThickness = 0.0f;
        menuTrigger.CornerRadius = UICornerRadius::All(4.0f);
        menuTrigger.Padding = UIThickness::Symmetric(10.0f, 5.0f);
        menuTrigger.TextColor = theme->GetToken("Text");
        menuTrigger.FontSize = 18.0f;
        menuTrigger.TransitionSeconds = 0.04f;
        theme->SetStyle("MenuTrigger", menuTrigger);

        UIStyleBox menuTriggerHover = menuTrigger;
        menuTriggerHover.FillColor = theme->GetToken("Surface2");
        menuTriggerHover.FillColorBottom = menuTriggerHover.FillColor;
        menuTriggerHover.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        theme->SetStyle("MenuTrigger:hover", menuTriggerHover);

        UIStyleBox menuPopup{};
        menuPopup.FillColor = theme->GetToken("Surface1");
        menuPopup.FillColorBottom = menuPopup.FillColor;
        menuPopup.BorderColor = theme->GetToken("Border");
        menuPopup.BorderThickness = 1.0f;
        menuPopup.ShadowColor = { 0.0f, 0.0f, 0.0f, 0.55f };
        menuPopup.ShadowOffset = { 0.0f, 6.0f };
        menuPopup.ShadowBlur = 14.0f;
        menuPopup.CornerRadius = UICornerRadius::All(5.0f);
        menuPopup.Padding = UIThickness::Symmetric(4.0f, 5.0f);
        menuPopup.TextColor = theme->GetToken("Text");
        menuPopup.FontSize = 18.0f;
        theme->SetStyle("MenuPopup", menuPopup);

        // A dialog (UIModal): the window's darkest colour, so the buttons and fields in it read as they do on a page.
        UIStyleBox dialog = menuPopup;
        dialog.FillColor = theme->GetToken("Background");
        dialog.FillColorBottom = dialog.FillColor;
        dialog.CornerRadius = UICornerRadius::All(12.0f);
        dialog.Padding = UIThickness::All(18.0f);
        dialog.FontSize = 16.0f;
        theme->SetStyle("Dialog", dialog);

        UIStyleBox menuItem{};
        menuItem.FillColor = { 0.0f, 0.0f, 0.0f, 0.0f };
        menuItem.FillColorBottom = menuItem.FillColor;
        menuItem.BorderThickness = 0.0f;
        menuItem.CornerRadius = UICornerRadius::All(4.0f);
        menuItem.Padding = UIThickness::Symmetric(12.0f, 6.0f);
        menuItem.TextColor = theme->GetToken("Text");
        menuItem.FontSize = 16.0f;
        menuItem.TransitionSeconds = 0.03f;
        theme->SetStyle("MenuItem", menuItem);

        UIStyleBox menuItemHover = menuItem;
        menuItemHover.FillColor = theme->GetToken("Accent");
        menuItemHover.FillColorBottom = menuItemHover.FillColor;
        menuItemHover.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        theme->SetStyle("MenuItem:hover", menuItemHover);

        UIStyleBox menuItemDisabled = menuItem;
        menuItemDisabled.TextColor = theme->GetToken("TextMuted");
        theme->SetStyle("MenuItem:disabled", menuItemDisabled);

        // A settings window's category list (UICategorySidebar) and its rows; the picked row is "on".
        UIStyleBox sidebar{};
        sidebar.FillColor = theme->GetToken("Surface0");
        sidebar.FillColorBottom = sidebar.FillColor;
        sidebar.Padding = UIThickness::All(12.0f);
        theme->SetStyle("Sidebar", sidebar);

        UIStyleBox sidebarItem = menuItem;
        sidebarItem.CornerRadius = UICornerRadius::All(8.0f);
        sidebarItem.Padding = UIThickness::Symmetric(12.0f, 9.0f);
        sidebarItem.TextColor = theme->GetToken("TextMuted");
        theme->SetStyle("SidebarItem", sidebarItem);
        UIStyleBox sidebarItemHover = sidebarItem;
        sidebarItemHover.FillColor = theme->GetToken("Surface2");
        sidebarItemHover.FillColorBottom = sidebarItemHover.FillColor;
        sidebarItemHover.TextColor = theme->GetToken("Text");
        theme->SetStyle("SidebarItem:hover", sidebarItemHover);
        UIStyleBox sidebarItemOn = sidebarItemHover;
        sidebarItemOn.FillColor = theme->GetToken("Surface3", theme->GetToken("Surface2"));
        sidebarItemOn.FillColorBottom = sidebarItemOn.FillColor;
        theme->SetStyle("SidebarItem.on", sidebarItemOn);
        theme->SetStyle("SidebarItem.on:hover", sidebarItemOn);

        // A settings window's page area, page column, the space between its cards, a card of settings and its title row
        // (UISettingsView, UIPropertyRows::Card).
        UIStyleBox settingsMain = background;
        settingsMain.Padding = UIThickness{ 32.0f, 24.0f, 32.0f, 32.0f };
        theme->SetStyle("SettingsMain", settingsMain);
        UIStyleBox settingsPage{};
        settingsPage.MaxWidth = 880.0f;
        settingsPage.AlignSelf = UIAlignment::Center;
        theme->SetStyle("SettingsPage", settingsPage);
        UIStyleBox settingsPageBody{};
        settingsPageBody.Gap = 12.0f;
        theme->SetStyle("SettingsPageBody", settingsPageBody);
        UIStyleBox settingsCard = card;
        settingsCard.Padding = UIThickness{ 16.0f, 2.0f, 16.0f, 8.0f };
        settingsCard.DividerColor = theme->GetToken("Border");
        theme->SetStyle("SettingsCard", settingsCard);
        UIStyleBox propertyGroup{};
        propertyGroup.Metrics = { { "divider_before", 0.0f } }; // (a setting's details stay with it in a card)
        propertyGroup.Padding = UIThickness{ 14.0f, 0.0f, 0.0f, 0.0f }; // (the indent of a setting's details)
        theme->SetStyle("PropertyGroup", propertyGroup);
        propertyGroup.Padding.Left = 24.0f; // (settings pages: wider rows, a deeper indent)
        theme->SetStyle("PropertyGroup.page", propertyGroup);
        theme->SetStyle("PropertyGroup.pagecard", propertyGroup);
        UIStyleBox propertyNote{}; // (UIPropertyRows::Text / Note: room above and below between a card's dividers)
        propertyNote.Padding = UIThickness{ 0.0f, 2.0f, 0.0f, 2.0f };
        theme->SetStyle("PropertyNote", propertyNote);
        propertyNote.Padding = UIThickness{ 0.0f, 10.0f, 0.0f, 10.0f };
        theme->SetStyle("PropertyNote.pagecard", propertyNote);
        // A solid chip with white text (UIBadge given this class: "Sample", "Yours"), one step lighter than a card.
        UIStyleBox pill{};
        pill.FillColor = theme->GetToken("Surface2");
        pill.FillColorBottom = pill.FillColor;
        pill.BorderColor = pill.FillColor;
        pill.BorderThickness = 0.0f;
        pill.CornerRadius = UICornerRadius::All(12.0f);
        pill.Padding = UIThickness{ 10.0f, 0.0f, 10.0f, 0.0f };
        pill.Height = 24.0f;
        pill.TextColor = theme->GetToken("Text");
        pill.FontSize = 12.5f;
        theme->SetStyle("Pill", pill);
        UIStyleBox settingsCardTitle{};
        settingsCardTitle.Height = 44.0f;
        settingsCardTitle.Gap = 10.0f;
        theme->SetStyle("SettingsCardTitle", settingsCardTitle);

        // Pick-one rows and picture cards (UIOptionList, UIPictureChoice); the picked one is "on".
        UIStyleBox choiceRow{};
        choiceRow.FillColor = { 0.0f, 0.0f, 0.0f, 0.0f };
        choiceRow.FillColorBottom = choiceRow.FillColor;
        choiceRow.BorderThickness = 0.0f;
        choiceRow.CornerRadius = UICornerRadius::All(6.0f);
        choiceRow.Padding = UIThickness::Symmetric(12.0f, 8.0f);
        choiceRow.Gap = 14.0f;
        choiceRow.TextColor = theme->GetToken("Text");
        choiceRow.FontSize = 16.0f;
        theme->SetStyle("ChoiceRow", choiceRow);
        UIStyleBox choiceRowHover = choiceRow;
        choiceRowHover.FillColor = theme->GetToken("Surface2");
        choiceRowHover.FillColorBottom = choiceRowHover.FillColor;
        theme->SetStyle("ChoiceRow:hover", choiceRowHover);
        UIStyleBox choiceRowOn = choiceRow;
        choiceRowOn.FillColor = theme->GetToken("Surface2");
        choiceRowOn.FillColorBottom = choiceRowOn.FillColor;
        theme->SetStyle("ChoiceRow.on", choiceRowOn);
        theme->SetStyle("ChoiceRow.on:hover", choiceRowOn);
        UIStyleBox choiceThumb{};
        choiceThumb.FillColor = theme->GetToken("Surface2");
        choiceThumb.FillColorBottom = choiceThumb.FillColor;
        choiceThumb.BorderThickness = 0.0f;
        choiceThumb.CornerRadius = UICornerRadius::All(6.0f);
        theme->SetStyle("ChoiceThumb", choiceThumb);
        UIStyleBox pictureChoice{};
        pictureChoice.Gap = 12.0f;
        pictureChoice.Metrics = { { "stack_below", 420.0f } };
        theme->SetStyle("PictureChoice", pictureChoice);
        UIStyleBox choiceCard = card;
        choiceCard.BorderThickness = 1.5f;
        choiceCard.Padding = UIThickness{ 10.0f, 10.0f, 10.0f, 12.0f };
        choiceCard.Gap = 4.0f;
        theme->SetStyle("ChoiceCard", choiceCard);
        UIStyleBox choiceCardHover = choiceCard;
        choiceCardHover.FillColor = theme->GetToken("Surface2");
        choiceCardHover.FillColorBottom = choiceCardHover.FillColor;
        theme->SetStyle("ChoiceCard:hover", choiceCardHover);
        UIStyleBox choiceCardOn = choiceCard;
        choiceCardOn.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("ChoiceCard.on", choiceCardOn);
        UIStyleBox choiceCardOnHover = choiceCardHover;
        choiceCardOnHover.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("ChoiceCard.on:hover", choiceCardOnHover);
        UIStyleBox choicePicture{};
        choicePicture.FillColor = theme->GetToken("Background");
        choicePicture.FillColorBottom = choicePicture.FillColor;
        choicePicture.BorderThickness = 0.0f;
        choicePicture.CornerRadius = UICornerRadius::All(4.0f);
        choicePicture.Height = 84.0f;
        theme->SetStyle("ChoicePicture", choicePicture);

        // A bound key, mouse button or gamepad input (UIKeyChip).
        UIStyleBox keyChip = sidebarItem;
        keyChip.FillColor = theme->GetToken("Surface2");
        keyChip.FillColorBottom = keyChip.FillColor;
        keyChip.Padding = UIThickness::Symmetric(10.0f, 6.0f);
        keyChip.TextColor = theme->GetToken("Text");
        keyChip.FontSize = 15.0f;
        theme->SetStyle("KeyChip", keyChip);
        UIStyleBox keyChipHover = keyChip;
        keyChipHover.FillColor = theme->GetToken("Surface3", theme->GetToken("Surface2"));
        keyChipHover.FillColorBottom = keyChipHover.FillColor;
        theme->SetStyle("KeyChip:hover", keyChipHover);
        theme->SetStyle("KeyChip.on", keyChipHover);

        UIStyleBox templateCard{};
        templateCard.FillColor = theme->GetToken("Surface1");
        templateCard.FillColorBottom = templateCard.FillColor;
        templateCard.BorderColor = theme->GetToken("Border");
        templateCard.BorderThickness = 1.5f;
        templateCard.CornerRadius = UICornerRadius::All(6.0f);
        templateCard.Padding = UIThickness::All(8.0f);
        templateCard.TextColor = theme->GetToken("Text");
        templateCard.FontSize = 18.0f;
        templateCard.TransitionSeconds = 0.08f;
        theme->SetStyle("TemplateCard", templateCard);

        UIStyleBox templateCardHover = templateCard;
        templateCardHover.FillColor = theme->GetToken("Surface2");
        templateCardHover.FillColorBottom = templateCardHover.FillColor;
        templateCardHover.BorderColor = theme->GetToken("Accent");
        theme->SetStyle("TemplateCard:hover", templateCardHover);

        UIStyleBox templateCardSelected = templateCard;
        templateCardSelected.FillColor = { 0.122f, 0.180f, 0.278f, 1.0f };
        templateCardSelected.FillColorBottom = templateCardSelected.FillColor;
        templateCardSelected.BorderColor = theme->GetToken("AccentHover");
        templateCardSelected.BorderThickness = 2.0f;
        theme->SetStyle("TemplateCard.selected", templateCardSelected);

        UIStyleBox templateCardSelectedHover = templateCardSelected;
        templateCardSelectedHover.FillColor = { 0.141f, 0.212f, 0.329f, 1.0f };
        templateCardSelectedHover.FillColorBottom = templateCardSelectedHover.FillColor;
        theme->SetStyle("TemplateCard.selected:hover", templateCardSelectedHover);

        UIStyleBox menuItemPrimary = menuItem;
        menuItemPrimary.FillColor = { 0.180f, 0.340f, 0.580f, 1.0f };
        menuItemPrimary.FillColorBottom = menuItemPrimary.FillColor;
        menuItemPrimary.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        theme->SetStyle("MenuItem.primary", menuItemPrimary);

        UIStyleBox separator{};
        separator.FillColor = theme->GetToken("Border");
        separator.FillColorBottom = separator.FillColor;
        separator.BorderThickness = 0.0f;
        separator.CornerRadius = UICornerRadius::All(0.0f);
        theme->SetStyle("Separator", separator);

        UIStyleBox tooltip = menuPopup;
        tooltip.Padding = UIThickness::Symmetric(10.0f, 6.0f);
        tooltip.FontSize = 18.0f;
        theme->SetStyle("Tooltip", tooltip);

        UIStyleBox titleClose{};
        titleClose.FillColor = { 0.0f, 0.0f, 0.0f, 0.0f };
        titleClose.FillColorBottom = titleClose.FillColor;
        titleClose.BorderThickness = 0.0f;
        titleClose.CornerRadius = UICornerRadius::All(0.0f);
        titleClose.Padding = UIThickness::All(0.0f);
        titleClose.TextColor = theme->GetToken("TextMuted");
        titleClose.FontSize = 16.0f;
        titleClose.TransitionSeconds = 0.05f;
        theme->SetStyle("TitleClose", titleClose);

        UIStyleBox titleCloseHover = titleClose;
        titleCloseHover.FillColor = theme->GetToken("Danger");
        titleCloseHover.FillColorBottom = titleCloseHover.FillColor;
        titleCloseHover.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        theme->SetStyle("TitleClose:hover", titleCloseHover);

        UIStyleBox titleClosePressed = titleCloseHover;
        titleClosePressed.FillColor = { 0.68f, 0.22f, 0.25f, 1.0f };
        titleClosePressed.FillColorBottom = titleClosePressed.FillColor;
        theme->SetStyle("TitleClose:pressed", titleClosePressed);

        theme->SetToken("FocusRing", { 0.35f, 0.62f, 0.99f, 0.90f });

        // Composable utility rules (used via StyleClasses, e.g. .Classes({"danger", "compact"})).
        {
            UIStylePatch compact{};
            compact.Padding = UIThickness::Symmetric(6.0f, 3.0f);
            compact.FontSize = 14.0f;
            theme->SetRule(".compact", compact);

            UIStylePatch spacious{};
            spacious.Padding = UIThickness::Symmetric(16.0f, 10.0f);
            theme->SetRule(".spacious", spacious);

            UIStylePatch elevated{};
            elevated.ShadowColor = { 0.0f, 0.0f, 0.0f, 0.42f };
            elevated.ShadowOffset = { 0.0f, 6.0f };
            elevated.ShadowBlur = 16.0f;
            theme->SetRule(".elevated", elevated);

            UIStylePatch pill{};
            pill.CornerRadius = UICornerRadius::All(999.0f);
            theme->SetRule(".pill", pill);

            UIStylePatch danger{};
            danger.FillToken = "Danger";
            danger.BorderToken = "Danger";
            danger.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
            theme->SetRule(".danger", danger);

            UIStylePatch success{};
            success.FillToken = "Success";
            success.BorderToken = "Success";
            success.TextColor = { 1.0f, 1.0f, 1.0f, 1.0f };
            theme->SetRule(".success", success);

            UIStylePatch warning{};
            warning.FillToken = "Warning";
            warning.BorderToken = "Warning";
            warning.TextColor = { 0.08f, 0.09f, 0.12f, 1.0f };
            theme->SetRule(".warning", warning);
        }

        return theme;
    }

    Ref<UITheme> UITheme::CreateLight()
    {
        Ref<UITheme> theme = CreateDefault();

        // Modern high-contrast light palette
        theme->SetToken("Background",   { 0.945f, 0.953f, 0.969f, 1.0f }); // #F1F3F7
        theme->SetToken("Surface0",     { 0.980f, 0.984f, 0.992f, 1.0f }); // #FAFBFD
        theme->SetToken("Surface1",     { 1.000f, 1.000f, 1.000f, 1.0f }); // #FFFFFF
        theme->SetToken("Surface2",     { 0.914f, 0.929f, 0.953f, 1.0f }); // #E9EDF3
        theme->SetToken("Border",       { 0.808f, 0.835f, 0.878f, 1.0f }); // #CED5E0
        theme->SetToken("Accent",       { 0.145f, 0.451f, 0.922f, 1.0f }); // #2573EB
        theme->SetToken("AccentHover",  { 0.114f, 0.380f, 0.827f, 1.0f }); // #1D61D3
        theme->SetToken("FocusRing",    { 0.145f, 0.451f, 0.922f, 0.85f });
        theme->SetToken("Success",      { 0.133f, 0.620f, 0.408f, 1.0f });
        theme->SetToken("Warning",      { 0.831f, 0.565f, 0.114f, 1.0f });
        theme->SetToken("Danger",       { 0.820f, 0.220f, 0.255f, 1.0f });
        theme->SetToken("Text",         { 0.102f, 0.122f, 0.165f, 1.0f }); // #1A1F2A
        theme->SetToken("TextMuted",    { 0.396f, 0.439f, 0.514f, 1.0f }); // #657083
        theme->SetToken("DisabledVeil", { 0.945f, 0.953f, 0.969f, 0.55f });

        auto rebind = [&](const std::string& selector, const UIColor& fill, const UIColor& border, const UIColor& text)
        {
            UIStyleBox box = theme->Resolve(selector, "", UIState::Normal);
            box.FillColor = fill;
            box.FillColorBottom = fill;
            box.BorderColor = border;
            box.TextColor = text;
            theme->SetStyle(selector, box);
        };

        const UIColor bg       = theme->GetToken("Background");
        const UIColor surf0    = theme->GetToken("Surface0");
        const UIColor surf1    = theme->GetToken("Surface1");
        const UIColor surf2    = theme->GetToken("Surface2");
        const UIColor border   = theme->GetToken("Border");
        const UIColor accent   = theme->GetToken("Accent");
        const UIColor accentH  = theme->GetToken("AccentHover");
        const UIColor text     = theme->GetToken("Text");
        const UIColor muted    = theme->GetToken("TextMuted");

        rebind("Background", bg, border, text);
        rebind("Surface",    surf0, border, text);
        rebind("SettingsView", surf0, border, text);
        rebind("SettingsMain", bg, border, text);
        rebind("SettingsCard", surf1, border, text);
        rebind("ChoiceCard", surf1, border, text);
        rebind("ChoicePicture", bg, border, text);
        {
            UIStyleBox settingsCard = theme->Resolve("SettingsCard", "", UIState::Normal);
            settingsCard.DividerColor = border; // (the light theme's line between a card's rows)
            theme->SetStyle("SettingsCard", settingsCard);
        }
        rebind("Label",      { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, text);
        rebind("Panel",      surf0, border, text);
        rebind("DockPanel",  surf0, border, text);
        rebind("Card",       surf1, border, text);
        rebind("TopBar",     surf1, border, text);
        rebind("Button",     surf1, border, text);
        rebind("Button:hover",   surf2, accent, text);
        rebind("Button:pressed", { 0.84f, 0.89f, 0.97f, 1.0f }, accentH, text);
        rebind("Button:disabled", surf0, border, muted);
        rebind("Button.primary", accent, accentH, { 1.0f, 1.0f, 1.0f, 1.0f });
        rebind("Button.primary:hover", accentH, accent, { 1.0f, 1.0f, 1.0f, 1.0f });
        rebind("TextInput",       surf1, border, text);
        rebind("TextInput:hover", surf1, accent, text);
        rebind("TextInput:focus", surf1, accent, text);
        rebind("CheckBox",        surf1, border, text);
        rebind("Slider",          surf2, border, muted);
        rebind("DragScalar",      surf1, border, text);
        rebind("MenuPopup",       surf1, border, text);
        rebind("Dialog",          bg, border, text);
        rebind("Tooltip",         surf1, border, text);

        return theme;
    }

    bool UITheme::LoadFromCssString(std::string_view css)
    {
        auto trim = [](std::string_view s)
        {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
            return s;
        };

        // Strip /* ... */ and // ... comments
        std::string clean;
        clean.reserve(css.size());
        for (size_t i = 0; i < css.size(); ++i)
        {
            if (i + 1 < css.size() && css[i] == '/' && css[i + 1] == '*')
            {
                const size_t end = css.find("*/", i + 2);
                if (end == std::string_view::npos) break;
                i = end + 1;
                continue;
            }
            if (i + 1 < css.size() && css[i] == '/' && css[i + 1] == '/')
            {
                const size_t end = css.find('\n', i + 2);
                if (end == std::string_view::npos) break;
                i = end;
                continue;
            }
            clean.push_back(css[i]);
        }

        UITheme staged;
        staged.m_Tokens = m_Tokens;
        staged.m_Styles = m_Styles;
        staged.m_Rules = m_Rules;
        staged.m_Settings = m_Settings;

        auto parseColorVal = [&](std::string_view v, UIColor& out) -> bool
        {
            v = trim(v);
            if (!v.empty() && v.front() == '"' && v.back() == '"' && v.size() >= 2)
                v = v.substr(1, v.size() - 2);
            if (!v.empty() && v.front() == '$')
            {
                out = staged.GetToken(v.substr(1), out);
                return true;
            }
            return ParseHexColor(v, out);
        };

        auto parseFloats = [](std::string_view v)
        {
            std::vector<float> vals;
            std::istringstream iss{ std::string(v) };
            float f = 0.0f;
            while (iss >> f)
                vals.push_back(f);
            return vals;
        };

        const std::string_view src(clean);
        size_t pos = 0;
        while (pos < src.size())
        {
            const size_t braceOpen = src.find('{', pos);
            if (braceOpen == std::string_view::npos)
                break;
            const size_t braceClose = src.find('}', braceOpen + 1);
            if (braceClose == std::string_view::npos)
                return false;

            const std::string_view selector = trim(src.substr(pos, braceOpen - pos));
            const std::string_view body = src.substr(braceOpen + 1, braceClose - braceOpen - 1);
            pos = braceClose + 1;

            if (selector.empty())
                continue;

            const bool isTokens = (selector == "@tokens" || selector == ":root");
            const bool isSettings = (selector == "@settings");
            UIStylePatch patch{};

            size_t dPos = 0;
            while (dPos < body.size())
            {
                size_t semi = body.find(';', dPos);
                if (semi == std::string_view::npos)
                    semi = body.size();
                const std::string_view decl = trim(body.substr(dPos, semi - dPos));
                dPos = semi + 1;
                if (decl.empty())
                    continue;
                const size_t colon = decl.find(':');
                if (colon == std::string_view::npos)
                    continue;

                const std::string_view prop = trim(decl.substr(0, colon));
                const std::string_view val = trim(decl.substr(colon + 1));

                if (isSettings)
                {
                    std::string_view v = val;
                    if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
                        v = v.substr(1, v.size() - 2);
                    staged.m_Settings[std::string(prop)] = std::string(v);
                    continue;
                }
                if (isTokens)
                {
                    UIColor c(1.0f);
                    if (parseColorVal(val, c))
                        staged.SetToken(std::string(prop), c);
                    continue;
                }

                if (prop == "fill" || prop == "background")
                {
                    if (!val.empty() && val.front() == '$')
                        patch.FillToken = std::string(val);
                    else
                    {
                        UIColor c{};
                        if (parseColorVal(val, c)) { patch.FillColor = c; patch.FillColorBottom = c; }
                    }
                }
                else if (prop == "fill-bottom" || prop == "fill_bottom")
                {
                    UIColor c{};
                    if (parseColorVal(val, c)) { patch.FillColorBottom = c; patch.UseGradient = true; }
                }
                else if (prop == "border-color" || prop == "border_color")
                {
                    if (!val.empty() && val.front() == '$')
                        patch.BorderToken = std::string(val);
                    else
                    {
                        UIColor c{};
                        if (parseColorVal(val, c)) patch.BorderColor = c;
                    }
                }
                else if (prop == "border-thickness" || prop == "border_thickness" || prop == "border-width")
                {
                    auto fs = parseFloats(val);
                    if (!fs.empty()) patch.BorderThickness = fs[0];
                }
                else if (prop == "shadow-color" || prop == "shadow_color")
                {
                    UIColor c{};
                    if (parseColorVal(val, c)) patch.ShadowColor = c;
                }
                else if (prop == "shadow-blur" || prop == "shadow_blur")
                {
                    auto fs = parseFloats(val);
                    if (!fs.empty()) patch.ShadowBlur = fs[0];
                }
                else if (prop == "shadow-offset" || prop == "shadow_offset")
                {
                    auto fs = parseFloats(val);
                    if (fs.size() >= 2) patch.ShadowOffset = UIVec2{ fs[0], fs[1] };
                }
                else if (prop == "corner-radius" || prop == "corner_radius" || prop == "radius")
                {
                    auto fs = parseFloats(val);
                    if (fs.size() == 1) patch.CornerRadius = UICornerRadius::All(fs[0]);
                    else if (fs.size() >= 4) patch.CornerRadius = UICornerRadius{ fs[0], fs[1], fs[2], fs[3] };
                }
                else if (prop == "padding")
                {
                    auto fs = parseFloats(val);
                    if (fs.size() == 1) patch.Padding = UIThickness::All(fs[0]);
                    else if (fs.size() == 2) patch.Padding = UIThickness::Symmetric(fs[0], fs[1]);
                    else if (fs.size() >= 4) patch.Padding = UIThickness{ fs[0], fs[1], fs[2], fs[3] };
                }
                else if (prop == "text-color" || prop == "text_color" || prop == "color")
                {
                    if (!val.empty() && val.front() == '$')
                        patch.TextToken = std::string(val);
                    else
                    {
                        UIColor c{};
                        if (parseColorVal(val, c)) patch.TextColor = c;
                    }
                }
                else if (prop == "font-size" || prop == "font_size")
                {
                    auto fs = parseFloats(val);
                    if (!fs.empty()) patch.FontSize = fs[0];
                }
                else if (prop == "font")
                {
                    std::string_view name = val;
                    if (name.size() >= 2 && (name.front() == '"' || name.front() == '\'') && name.back() == name.front())
                        name = name.substr(1, name.size() - 2);
                    patch.Font = std::string(name);
                }
                else if (prop == "child-variant" || prop == "child_variant")
                {
                    patch.ChildVariant = std::string(val);
                }
                else if (prop == "transition-ms" || prop == "transition_ms")
                {
                    auto fs = parseFloats(val);
                    if (!fs.empty()) patch.TransitionSeconds = std::max(0.0f, fs[0] / 1000.0f);
                }
                else if (prop == "height" || prop == "min-height" || prop == "min_height" || prop == "width" || prop == "min-width" ||
                         prop == "min_width" || prop == "max-width" || prop == "max_width" || prop == "gap")
                {
                    auto fs = parseFloats(val);
                    if (fs.empty()) continue;
                    const std::string key = MetricName(prop);
                    if (key == "height") patch.Height = fs[0];
                    else if (key == "min_height") patch.MinHeight = fs[0];
                    else if (key == "width") patch.Width = fs[0];
                    else if (key == "min_width") patch.MinWidth = fs[0];
                    else if (key == "max_width") patch.MaxWidth = fs[0];
                    else patch.Gap = fs[0];
                }
                else if (prop == "align-self" || prop == "align_self")
                {
                    patch.AlignSelf = ReadAlign(val, UIAlignment::Start);
                }
                else if (prop == "divider")
                {
                    UIColor c{};
                    if (parseColorVal(val, c)) patch.DividerColor = c;
                }
                else if (prop.size() > 2 && prop[0] == '-' && prop[1] == '-')
                {
                    auto fs = parseFloats(val);
                    if (!fs.empty()) SetMetric(patch.Metrics, MetricName(prop), fs[0]);
                }
            }

            if (!isTokens && !isSettings)
                staged.SetRule(std::string(selector), patch);
        }

        m_Tokens = std::move(staged.m_Tokens);
        m_Styles = std::move(staged.m_Styles);
        m_Rules = std::move(staged.m_Rules);
        m_Settings = std::move(staged.m_Settings);
        ++m_Version;
        return true;
    }

    bool UITheme::LoadFromFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path);
        if (!stream.is_open())
        {
            LogMessage(LogLevel::Warn, "UITheme: Could not open '" + path.string() + "', keeping current styles");
            return false;
        }

        try
        {
            std::stringstream ss;
            ss << stream.rdbuf();
            const std::string content = ss.str();

            // Auto-detect CSS-like .nstyle format (contains '{' and '}' blocks without top-level YAML "styles:" map).
            if (content.find('{') != std::string::npos && content.find('}') != std::string::npos &&
                content.find("styles:") == std::string::npos)
            {
                if (LoadFromCssString(content))
                {
                    m_WatchedPath = path;
                    LogMessage(LogLevel::Info, "UITheme: Loaded CSS-style '" + path.string() + "'");
                    return true;
                }
                return false;
            }

            YAML::Node root = YAML::Load(content);
            if (!root || !root.IsMap())
            {
                LogMessage(LogLevel::Error, "UITheme: Invalid root map in '" + path.string() + "'");
                return false;
            }

            // Stage into a temporary theme so parse failures never leave m_Tokens/m_Styles half-mutated.
            UITheme staged;
            staged.m_Tokens = m_Tokens;
            staged.m_Styles = m_Styles;
            staged.m_Rules = m_Rules;
            staged.m_Settings = m_Settings;

            if (const YAML::Node tokens = root["tokens"]; tokens && tokens.IsMap())
            {
                for (const auto& kv : tokens)
                    staged.SetToken(kv.first.as<std::string>(), ReadColorNode(kv.second, staged, UIColor(1.0f)));
            }

            if (const YAML::Node settings = root["settings"]; settings && settings.IsMap())
            {
                for (const auto& kv : settings)
                    if (kv.second.IsScalar())
                        staged.m_Settings[kv.first.as<std::string>()] = kv.second.as<std::string>();
            }

            if (const YAML::Node styles = root["styles"]; styles && styles.IsMap())
            {
                for (const auto& kv : styles)
                {
                    const std::string key = kv.first.as<std::string>();
                    UIStyleBox box{};
                    if (const size_t colonPos = key.find(':'); colonPos != std::string::npos)
                    {
                        const std::string baseKey = key.substr(0, colonPos);
                        if (staged.m_Styles.contains(baseKey))
                            box = staged.m_Styles[baseKey];
                        else if (const size_t dotPos = baseKey.find('.'); dotPos != std::string::npos && staged.m_Styles.contains(baseKey.substr(0, dotPos)))
                            box = staged.m_Styles[baseKey.substr(0, dotPos)];
                        else if (staged.m_Styles.contains(key))
                            box = staged.m_Styles[key];
                    }
                    else if (const size_t dotPos = key.find('.'); dotPos != std::string::npos)
                    {
                        const std::string baseKey = key.substr(0, dotPos);
                        if (staged.m_Styles.contains(baseKey))
                            box = staged.m_Styles[baseKey];
                        else if (staged.m_Styles.contains(key))
                            box = staged.m_Styles[key];
                    }
                    else if (staged.m_Styles.contains(key))
                    {
                        box = staged.m_Styles[key];
                    }
                    ApplyStyleNode(kv.second, staged, box);
                    staged.m_Styles[key] = box;
                    staged.m_Rules[key] = ReadStylePatch(kv.second, staged);
                }
            }

            m_Tokens = std::move(staged.m_Tokens);
            m_Styles = std::move(staged.m_Styles);
            m_Rules = std::move(staged.m_Rules);
            m_Settings = std::move(staged.m_Settings);
            ++m_Version;
            m_WatchedPath = path;
            LogMessage(LogLevel::Info, "UITheme: Loaded '" + path.string() + "'");
            return true;
        }
        catch (const std::exception& e)
        {
            LogMessage(LogLevel::Error, "UITheme: Failed to parse '" + path.string() + "': " + e.what());
            return false;
        }
    }

    bool UITheme::PollHotReload()
    {
        if (!m_PendingReload.exchange(false, std::memory_order_acq_rel) || m_WatchedPath.empty())
            return false;
        return LoadFromFile(m_WatchedPath);
    }

    void UITheme::SetToken(const std::string& name, const UIColor& color)
    {
        ++m_Version;
        m_Tokens[name] = color;
    }

    UIColor UITheme::GetToken(std::string_view name, const UIColor& fallback) const
    {
        if (auto it = m_Tokens.find(name); it != m_Tokens.end())
            return it->second;
        return fallback;
    }

    void UITheme::SetSetting(const std::string& name, const std::string& value)
    {
        ++m_Version;
        m_Settings[name] = value;
    }

    std::string UITheme::GetSetting(std::string_view name, std::string_view fallback) const
    {
        if (auto it = m_Settings.find(name); it != m_Settings.end())
            return it->second;
        return std::string(fallback);
    }

    void UITheme::SetStyle(const std::string& selector, const UIStyleBox& style)
    {
        ++m_Version;
        m_Styles[selector] = style;
    }

    void UITheme::SetRule(const std::string& selector, const UIStylePatch& rule)
    {
        ++m_Version;
        m_Rules[selector] = rule;
    }

    void UITheme::ApplyContextLayout(UIStyleBox& box, std::string_view className, std::string_view contextVariant,
                                     std::string_view ownVariant) const
    {
        if (contextVariant.empty() || contextVariant == ownVariant)
            return;
        auto rule = [&](std::string_view cls, std::string_view variant) -> const UIStylePatch*
        {
            std::string key(cls);
            key += '.';
            key += variant;
            const auto it = m_Rules.find(key);
            return it != m_Rules.end() ? &it->second : nullptr;
        };
        // (a theme without a Dropdown style draws drop-downs as buttons: Resolve's stand-in)
        const bool dropdownAsButton = className == "Dropdown" && m_Styles.find(className) == m_Styles.end() && m_Rules.find(className) == m_Rules.end();
        const std::string_view cls = dropdownAsButton ? std::string_view("Button") : className;
        const UIStylePatch* context = rule(cls, contextVariant);
        if (!context)
            return;
        const UIStylePatch* own = ownVariant.empty() ? nullptr : rule(cls, ownVariant);
        auto take = [&](const auto& field, const auto& ownField, auto& target)
        {
            if (field && !(own && ownField))
                target = *field;
        };
        take(context->Padding, own ? own->Padding : std::nullopt, box.Padding);
        take(context->FontSize, own ? own->FontSize : std::nullopt, box.FontSize);
        take(context->Height, own ? own->Height : std::nullopt, box.Height);
        take(context->MinHeight, own ? own->MinHeight : std::nullopt, box.MinHeight);
        take(context->Width, own ? own->Width : std::nullopt, box.Width);
        take(context->MinWidth, own ? own->MinWidth : std::nullopt, box.MinWidth);
        take(context->MaxWidth, own ? own->MaxWidth : std::nullopt, box.MaxWidth);
        take(context->Gap, own ? own->Gap : std::nullopt, box.Gap);
    }

    UIStyleBox UITheme::Resolve(std::string_view className, std::string_view variant, UIState state) const
    {
        static const std::vector<std::string> kEmptyClasses;
        return Resolve(className, variant, kEmptyClasses, state, nullptr);
    }

    UIStyleBox UITheme::Resolve(
        std::string_view className,
        std::string_view variant,
        const std::vector<std::string>& extraClasses,
        UIState state,
        const UIStylePatch* inlineOverride) const
    {
        // A class the theme leaves out that has a natural stand-in: a drop-down (UIDropdown) is drawn as a button.
        // It resolves as a Button, then any Dropdown.<variant> / Dropdown:<state> rules the theme does have go on top,
        // so a theme can restyle drop-downs in one place (for example Dropdown.inset) without a full Dropdown style.
        if (className == "Dropdown" && m_Styles.find(className) == m_Styles.end() && m_Rules.find(className) == m_Rules.end())
        {
            UIStyleBox result = Resolve("Button", variant, extraClasses, state, nullptr);
            auto patch = [&](const std::string& key)
            {
                if (auto rit = m_Rules.find(key); rit != m_Rules.end())
                    rit->second.ApplyTo(result, this);
                else if (auto it = m_Styles.find(key); it != m_Styles.end())
                    result = it->second;
            };
            const std::string variantKey = variant.empty() ? std::string() : "Dropdown." + std::string(variant);
            if (!variantKey.empty())
                patch(variantKey);
            const UIThickness basePadding = result.Padding;
            const float baseFontSize = result.FontSize;
            const std::string baseFont = result.Font;
            const std::string baseChildVariant = result.ChildVariant;
            const UIStyleBox baseLayout = result;
            auto patchState = [&](const char* suffix)
            {
                patch(std::string("Dropdown") + suffix);
                if (!variantKey.empty())
                    patch(variantKey + suffix);
            };
            if (HasState(state, UIState::Disabled))
                patchState(":disabled");
            else
            {
                if (HasState(state, UIState::Focused))
                    patchState(":focus");
                if (HasState(state, UIState::Hovered))
                    patchState(":hover");
                if (HasState(state, UIState::Pressed))
                {
                    patchState(":active");
                    patchState(":pressed");
                }
            }
            result.Padding = basePadding;
            result.FontSize = baseFontSize;
            result.Font = baseFont;
            result.ChildVariant = baseChildVariant;
            CopyLayoutKeys(baseLayout, result);
            if (inlineOverride && !inlineOverride->Empty())
                inlineOverride->ApplyTo(result, this);
            return result;
        }

        UIStyleBox result{};

        auto applyFullIfFound = [&](std::string_view key) -> bool
        {
            if (auto it = m_Styles.find(key); it != m_Styles.end())
            {
                result = it->second;
                return true;
            }
            if (auto rit = m_Rules.find(key); rit != m_Rules.end())
            {
                rit->second.ApplyTo(result, this);
                return true;
            }
            return false;
        };

        auto applyPatchOrFull = [&](std::string_view key) -> bool
        {
            if (auto rit = m_Rules.find(key); rit != m_Rules.end())
            {
                rit->second.ApplyTo(result, this);
                return true;
            }
            if (auto it = m_Styles.find(key); it != m_Styles.end())
            {
                result = it->second;
                return true;
            }
            return false;
        };

        if (applyFullIfFound(className))
        {
            // A CSS rule for a class the theme already has a full style for (the default theme's Button) goes on top of it. (YAML
            // merges its rules into the full styles when it loads, so applying the same rule again changes nothing.)
            if (auto rit = m_Rules.find(className); rit != m_Rules.end() && m_Styles.find(className) != m_Styles.end())
                rit->second.ApplyTo(result, this);
        }

        std::string base(className);
        bool hasVariantStyle = false;
        if (!variant.empty())
        {
            base += ".";
            base += variant;
            hasVariantStyle = applyPatchOrFull(base);
        }

        // Apply extra utility / modifier classes (.cls and className.cls) in order.
        std::string scratch;
        for (const std::string& extra : extraClasses)
        {
            if (extra.empty())
                continue;
            scratch.assign(".");
            scratch.append(extra);
            applyPatchOrFull(scratch);

            scratch.assign(className);
            scratch.push_back('.');
            scratch.append(extra);
            applyPatchOrFull(scratch);
        }

        const UIThickness basePadding = result.Padding;
        const float baseFontSize = result.FontSize;
        const std::string baseFont = result.Font;
        const std::string baseChildVariant = result.ChildVariant;
        const UIStyleBox baseLayout = result;
        // A variant that changes only sizes or text (Button.compact: a height, a padding) keeps the base class's state fills: only a
        // variant with a fill of its own (Button.inset) needs its own :hover / :pressed fills.
        bool variantSetsFill = hasVariantStyle;
        if (hasVariantStyle)
        {
            if (auto vr = m_Rules.find(base); vr != m_Rules.end())
                variantSetsFill = vr->second.FillColor.has_value() || vr->second.FillColorBottom.has_value() || !vr->second.FillToken.empty();
        }

        auto applyStateSuffix = [&](std::string_view suffix)
        {
            // Apply base class state rule if it's a partial patch (safe over variants), or when no variant style exists.
            scratch.assign(className);
            scratch.append(suffix);
            if (auto rit = m_Rules.find(scratch); rit != m_Rules.end())
            {
                if (!variantSetsFill || variant.empty())
                    rit->second.ApplyTo(result, this);
                else
                {
                    // When a variant has its own explicit state rule, let that win; otherwise apply non-fill tweaks cleanly.
                    std::string varKey = base;
                    varKey.append(suffix);
                    if (!m_Rules.contains(varKey) && !m_Styles.contains(varKey))
                    {
                        UIStylePatch safePatch = rit->second;
                        safePatch.FillColor.reset();
                        safePatch.FillColorBottom.reset();
                        safePatch.FillToken.clear();
                        safePatch.ApplyTo(result, this);
                    }
                }
            }
            else if (!hasVariantStyle)
            {
                applyFullIfFound(scratch);
            }

            if (!variant.empty())
            {
                scratch.assign(base);
                scratch.append(suffix);
                applyPatchOrFull(scratch);
            }

            for (const std::string& extra : extraClasses)
            {
                if (extra.empty())
                    continue;
                scratch.assign(".");
                scratch.append(extra);
                scratch.append(suffix);
                applyPatchOrFull(scratch);

                scratch.assign(className);
                scratch.push_back('.');
                scratch.append(extra);
                scratch.append(suffix);
                applyPatchOrFull(scratch);
            }
        };

        if (HasState(state, UIState::Disabled))
            applyStateSuffix(":disabled");
        else
        {
            if (HasState(state, UIState::Focused))
                applyStateSuffix(":focus");
            if (HasState(state, UIState::Hovered))
                applyStateSuffix(":hover");
            if (HasState(state, UIState::Pressed))
                applyStateSuffix(":active");
            if (HasState(state, UIState::Pressed))
                applyStateSuffix(":pressed");
        }

        // Keep layout metrics stable across hover/focus/pressed/disabled states.
        result.Padding = basePadding;
        result.FontSize = baseFontSize;
        result.Font = baseFont;
        result.ChildVariant = baseChildVariant;
        CopyLayoutKeys(baseLayout, result);

        // Per-element inline style overrides always take final precedence.
        if (inlineOverride && !inlineOverride->Empty())
            inlineOverride->ApplyTo(result, this);

        return result;
    }
}

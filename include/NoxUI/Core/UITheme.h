#pragma once

#include <atomic>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "NoxUI/Core/UIRef.h"
#include "NoxUI/Core/UITypes.h"

namespace NoxUI
{
    struct UIStyleBox
    {
        UIColor FillColor{ 0.094f, 0.110f, 0.149f, 1.0f };
        UIColor FillColorBottom{ 0.094f, 0.110f, 0.149f, 1.0f };
        bool UseGradient = false;

        UIColor BorderColor{ 0.200f, 0.235f, 0.322f, 1.0f };
        float BorderThickness = 0.0f;

        UIColor ShadowColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        UIVec2 ShadowOffset{ 0.0f, 4.0f };
        float ShadowBlur = 0.0f;

        UICornerRadius CornerRadius = UICornerRadius::All(3.0f);
        UIThickness Padding = UIThickness::All(8.0f);

        UIColor TextColor{ 0.92f, 0.94f, 0.98f, 1.0f };
        float FontSize = 18.0f;
        // A registered font name (UIFont::RegisterFontPath, e.g. "Medium", "SemiBold") or a font file; empty is the default font.
        // An element's own FontName wins over it. Like FontSize it stays the same in every state (hover, pressed, ...).
        std::string Font;
        // The variant the controls inside take when they have none of their own (UIElement::ChildStyleVariant; .nstyle
        // `child_variant`): a "Card" with `child_variant: inset` gives its fields the darker inset look. The same in every state.
        std::string ChildVariant;

        float TransitionSeconds = 0.10f;

        // ---- Layout, CSS-like (.nstyle keys in brackets). 0 = not set: the element's own sizes from code apply. The same in every
        // state (a hover never moves anything). Sizes are design pixels: the context scales the whole UI (UIContext::SetDisplayScale).
        float Height = 0.0f;    // [height] the element is this high (a parent that gives it more centres it in the extra room)
        float MinHeight = 0.0f; // [min_height]
        float Width = 0.0f;     // [width] the element is this wide
        float MinWidth = 0.0f;  // [min_width] never narrower (a docked panel, a page column)
        float MaxWidth = 0.0f;  // [max_width] never wider: given more room it sits where `align_self` says (a centred page column)
        // [align_self: start | center | end] where an element capped by max_width / height sits in the room its parent gives it.
        UIAlignment AlignSelf = UIAlignment::Start;
        // [gap] the space between a container's children (UIStackBox Spacing, UIGridBox / UIGrid column and row spacing); below 0: not set.
        float Gap = -1.0f;
        // [divider] a 1 px line a vertical stack draws between its visible children (rows of a settings card); alpha 0: none.
        UIColor DividerColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        // Named numbers a widget reads (.nstyle `metrics: { label_width: 200 }`, CSS `--label-width: 200`): what is particular to
        // one widget (a property row's label column, the width below which it stacks) without a field of its own here.
        std::vector<std::pair<std::string, float>> Metrics;
        float Metric(std::string_view name, float fallback) const
        {
            for (const auto& m : Metrics)
                if (m.first == name)
                    return m.second;
            return fallback;
        }
        bool LayoutEqual(const UIStyleBox& o) const
        {
            return Height == o.Height && MinHeight == o.MinHeight && Width == o.Width && MinWidth == o.MinWidth && MaxWidth == o.MaxWidth &&
                   AlignSelf == o.AlignSelf && Gap == o.Gap && DividerColor == o.DividerColor && Metrics == o.Metrics;
        }

        static UIStyleBox Lerp(const UIStyleBox& a, const UIStyleBox& b, float t);
        // Every float within `epsilon` of the other's, the rest the same: a transition this close has arrived (UIElement snaps it).
        static bool Near(const UIStyleBox& a, const UIStyleBox& b, float epsilon)
        {
            const auto close = [epsilon](float x, float y) { return x == y || (x - y <= epsilon && y - x <= epsilon); };
            const auto close4 = [&close](const glm::vec4& x, const glm::vec4& y) { return close(x.x, y.x) && close(x.y, y.y) && close(x.z, y.z) && close(x.w, y.w); };
            return close4(a.FillColor, b.FillColor) && close4(a.FillColorBottom, b.FillColorBottom) && a.UseGradient == b.UseGradient &&
                   close4(a.BorderColor, b.BorderColor) && close(a.BorderThickness, b.BorderThickness) && close4(a.ShadowColor, b.ShadowColor) &&
                   close(a.ShadowOffset.x, b.ShadowOffset.x) && close(a.ShadowOffset.y, b.ShadowOffset.y) && close(a.ShadowBlur, b.ShadowBlur) &&
                   close(a.CornerRadius.TopLeft, b.CornerRadius.TopLeft) && close(a.CornerRadius.TopRight, b.CornerRadius.TopRight) &&
                   close(a.CornerRadius.BottomRight, b.CornerRadius.BottomRight) && close(a.CornerRadius.BottomLeft, b.CornerRadius.BottomLeft) &&
                   close(a.Padding.Left, b.Padding.Left) && close(a.Padding.Top, b.Padding.Top) && close(a.Padding.Right, b.Padding.Right) &&
                   close(a.Padding.Bottom, b.Padding.Bottom) && close4(a.TextColor, b.TextColor) && close(a.FontSize, b.FontSize) &&
                   a.Font == b.Font && a.ChildVariant == b.ChildVariant && a.TransitionSeconds == b.TransitionSeconds && a.LayoutEqual(b);
        }
        // Every field the same value (floats compared as values).
        static bool Equal(const UIStyleBox& a, const UIStyleBox& b)
        {
            return a.FillColor == b.FillColor && a.FillColorBottom == b.FillColorBottom && a.UseGradient == b.UseGradient &&
                   a.BorderColor == b.BorderColor && a.BorderThickness == b.BorderThickness && a.ShadowColor == b.ShadowColor &&
                   a.ShadowOffset == b.ShadowOffset && a.ShadowBlur == b.ShadowBlur && a.CornerRadius.TopLeft == b.CornerRadius.TopLeft &&
                   a.CornerRadius.TopRight == b.CornerRadius.TopRight && a.CornerRadius.BottomRight == b.CornerRadius.BottomRight &&
                   a.CornerRadius.BottomLeft == b.CornerRadius.BottomLeft && a.Padding.Left == b.Padding.Left && a.Padding.Top == b.Padding.Top &&
                   a.Padding.Right == b.Padding.Right && a.Padding.Bottom == b.Padding.Bottom && a.TextColor == b.TextColor &&
                   a.FontSize == b.FontSize && a.Font == b.Font && a.ChildVariant == b.ChildVariant && a.TransitionSeconds == b.TransitionSeconds &&
                   a.LayoutEqual(b);
        }
    };

    class UITheme;

    // Partial style override: only populated fields replace the underlying UIStyleBox.
    // Used for CSS/XAML-style theme rules (.class, :hover, :focus) and per-element inline overrides.
    struct UIStylePatch
    {
        std::optional<UIColor> FillColor;
        std::optional<UIColor> FillColorBottom;
        std::optional<bool> UseGradient;

        std::optional<UIColor> BorderColor;
        std::optional<float> BorderThickness;

        std::optional<UIColor> ShadowColor;
        std::optional<UIVec2> ShadowOffset;
        std::optional<float> ShadowBlur;

        std::optional<UICornerRadius> CornerRadius;
        std::optional<UIThickness> Padding;

        std::optional<UIColor> TextColor;
        std::optional<float> FontSize;
        std::optional<std::string> Font;
        std::optional<std::string> ChildVariant;
        std::optional<float> TransitionSeconds;
        std::optional<float> Height, MinHeight, Width, MinWidth, MaxWidth, Gap;
        std::optional<UIAlignment> AlignSelf;
        std::optional<UIColor> DividerColor;
        std::vector<std::pair<std::string, float>> Metrics; // (added to the box's, replacing the same names)

        // Optional theme token names (e.g. "Accent", "Danger") resolved dynamically at Resolve() time.
        std::string FillToken;
        std::string BorderToken;
        std::string TextToken;

        bool Empty() const
        {
            return !FillColor && !FillColorBottom && !UseGradient && !BorderColor && !BorderThickness &&
                   !ShadowColor && !ShadowOffset && !ShadowBlur && !CornerRadius && !Padding &&
                   !TextColor && !FontSize && !Font && !ChildVariant && !TransitionSeconds && !Height && !MinHeight && !Width &&
                   !MinWidth && !MaxWidth && !Gap && !AlignSelf && !DividerColor && Metrics.empty() &&
                   FillToken.empty() && BorderToken.empty() && TextToken.empty();
        }

        void ApplyTo(UIStyleBox& box, const UITheme* theme = nullptr) const;
    };

    class UITheme : public RefCounted
    {
    public:
        UITheme() = default;

        static Ref<UITheme> CreateDefault();
        static Ref<UITheme> CreateLight();

        // Loads a .nstyle file (auto-detects fast CSS-like syntax or YAML). Falls back safely on parse errors.
        bool LoadFromFile(const std::filesystem::path& path);
        // Parses a CSS-like .nstyle string (zero-dependency, microseconds to parse).
        bool LoadFromCssString(std::string_view css);

        // Associates a .nstyle file path and flags a pending hot-reload request.
        void SetWatchedFile(const std::filesystem::path& path) { m_WatchedPath = path; }
        void RequestHotReload() { m_PendingReload.store(true, std::memory_order_release); }

        // Polls any pending hot reload on the main thread. Returns true if reloaded.
        bool PollHotReload();
        // Changes whenever a token or a style may have changed (SetToken, SetStyle, LoadFromFile): what was drawn may look different.
        uint64_t GetVersion() const { return m_Version; }

        void SetToken(const std::string& name, const UIColor& color);
        UIColor GetToken(std::string_view name, const UIColor& fallback = { 1.0f, 1.0f, 1.0f, 1.0f }) const;
        // Colour tokens every widget may read: Background, Surface0-2, Border, Accent, AccentHover, OnAccent (marks and text drawn
        // on an Accent fill: a checkbox's tick, a switch's knob when on), Success, Warning, Danger, Text, TextMuted.

        // Named settings that are not colours (the YAML map "settings:", or "@settings { name: value; }"): switches an application
        // reads, e.g. the editor's "category_icons: mono|color". Values are kept as written (quotes removed).
        void SetSetting(const std::string& name, const std::string& value);
        std::string GetSetting(std::string_view name, std::string_view fallback = {}) const;

        void SetStyle(const std::string& selector, const UIStyleBox& style);
        void SetRule(const std::string& selector, const UIStylePatch& rule);

        // Resolves style for (className, variant, state), layering:
        // Base -> className -> className.variant -> :hover/:pressed/:focused/:disabled.
        UIStyleBox Resolve(std::string_view className, std::string_view variant, UIState state) const;

        // Full cascade: className -> className.variant -> extra classes (.cls / className.cls)
        // -> partial state rules (:focus/:hover/:active/:pressed/:disabled) -> inline element overrides.
        UIStyleBox Resolve(
            std::string_view className,
            std::string_view variant,
            const std::vector<std::string>& extraClasses,
            UIState state,
            const UIStylePatch* inlineOverride = nullptr) const;

        // An element with a variant of its own (a button that is "on", a segment) inside a container that passes a variant down
        // ("panel", "inset"): the passed-down variant still gives it its sizes -- height, min/max sizes, padding, text size, gap --
        // where its own variant does not set them, so an "on" button in a panel is as high as the panel's other buttons.
        void ApplyContextLayout(UIStyleBox& box, std::string_view className, std::string_view contextVariant,
                                std::string_view ownVariant) const;

    private:
        struct StringHash
        {
            using is_transparent = void;
            size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
            size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
            size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
        };

        std::unordered_map<std::string, UIColor, StringHash, std::equal_to<>> m_Tokens;
        std::unordered_map<std::string, UIStyleBox, StringHash, std::equal_to<>> m_Styles;
        std::unordered_map<std::string, UIStylePatch, StringHash, std::equal_to<>> m_Rules;
        std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> m_Settings;
        std::filesystem::path m_WatchedPath;
        std::atomic<bool> m_PendingReload{ false };
        uint64_t m_Version = 0;
    };
}

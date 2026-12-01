#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace NoxUI
{
    using UIVec2 = glm::vec2;
    using UIColor = glm::vec4;
    using UITextureID = uint64_t;
    inline constexpr UITextureID kInvalidTextureID = ~0ull;

    struct UIThickness
    {
        float Left = 0.0f;
        float Top = 0.0f;
        float Right = 0.0f;
        float Bottom = 0.0f;

        static constexpr UIThickness All(float v) { return { v, v, v, v }; }
        static constexpr UIThickness Symmetric(float horiz, float vert) { return { horiz, vert, horiz, vert }; }

        constexpr float Horizontal() const { return Left + Right; }
        constexpr float Vertical() const { return Top + Bottom; }
    };

    struct UICornerRadius
    {
        float TopLeft = 0.0f;
        float TopRight = 0.0f;
        float BottomRight = 0.0f;
        float BottomLeft = 0.0f;

        static constexpr UICornerRadius All(float r) { return { r, r, r, r }; }
        glm::vec4 ToVec4() const { return { TopLeft, TopRight, BottomRight, BottomLeft }; }
    };

    struct UIRect
    {
        UIVec2 Min{ 0.0f, 0.0f };
        UIVec2 Max{ 0.0f, 0.0f };

        float Width() const { return std::max(0.0f, Max.x - Min.x); }
        float Height() const { return std::max(0.0f, Max.y - Min.y); }
        UIVec2 Size() const { return { Width(), Height() }; }
        UIVec2 Center() const { return (Min + Max) * 0.5f; }

        bool Contains(const UIVec2& p) const
        {
            return p.x >= Min.x && p.x <= Max.x && p.y >= Min.y && p.y <= Max.y;
        }

        UIRect Inset(const UIThickness& t) const
        {
            UIRect r;
            r.Min = { Min.x + t.Left, Min.y + t.Top };
            r.Max = { std::max(r.Min.x, Max.x - t.Right), std::max(r.Min.y, Max.y - t.Bottom) };
            return r;
        }
    };

    enum class UISizeMode : uint8_t
    {
        Auto = 0,  // Sizes to content (ComputeDesiredSize)
        Fixed,     // Uses FixedSize
        Fill       // Expands to fill available parent space (weighted by FlexWeight)
    };

    enum class UIAlignment : uint8_t
    {
        Start = 0,
        Center,
        End,
        Stretch
    };

    enum class UIVisibility : uint8_t
    {
        Visible = 0, // Measured, arranged, painted, and hit-tested
        Hidden,      // Measured and arranged (reserves layout space), but not painted or hit-tested
        Collapsed    // Takes 0 layout space, not painted or hit-tested
    };

    enum class UIBlendMode : uint8_t
    {
        Normal = 0,   // Standard alpha blend (SrcAlpha, OneMinusSrcAlpha)
        Additive = 1, // Additive glow/smoke (SrcAlpha, One)
        Screen = 2,   // Lighten/foreground overlay (1 - (1-a)*(1-b))
        Multiply = 3  // Darken/film grain (dst * lerp(1, src, a))
    };

    enum class UIDock : uint8_t
    {
        Left = 0,
        Top,
        Right,
        Bottom,
        Fill
    };

    enum class UIAnchorPreset : uint8_t
    {
        TopLeft = 0,
        TopCenter,
        TopRight,
        CenterLeft,
        Center,
        CenterRight,
        BottomLeft,
        BottomCenter,
        BottomRight,
        TopWide,
        BottomWide,
        LeftWide,
        RightWide,
        FullRect
    };

    // WPF / NoesisGUI-style grid track sizing: Auto (content), Px (fixed), or Star (proportional).
    struct UIGridLength
    {
        enum class Unit : uint8_t
        {
            Auto = 0,
            Pixel,
            Star
        };

        Unit Type = Unit::Star;
        float Value = 1.0f;

        static constexpr UIGridLength Auto() { return { Unit::Auto, 0.0f }; }
        static constexpr UIGridLength Px(float pixels) { return { Unit::Pixel, pixels }; }
        static constexpr UIGridLength Star(float weight = 1.0f) { return { Unit::Star, weight }; }
    };

    enum class UIHitTestMode : uint8_t
    {
        Self = 0,    // Can be hit and consumes pointer events
        PassThrough, // Transparent to pointer, but children can be hit
        None         // Ignored by hit-testing (and children too)
    };

    enum class UICursorShape : uint8_t
    {
        Default = 0,
        ResizeEW,
        ResizeNS,
        ResizeNWSE,
        ResizeNESW,
        Hand
    };

    enum class UIState : uint8_t
    {
        Normal   = 0,
        Hovered  = 1 << 0,
        Pressed  = 1 << 1,
        Focused  = 1 << 2,
        Disabled = 1 << 3
    };

    inline UIState operator|(UIState a, UIState b)
    {
        return static_cast<UIState>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
    }
    inline UIState operator&(UIState a, UIState b)
    {
        return static_cast<UIState>(static_cast<uint8_t>(a) & static_cast<uint8_t>(b));
    }
    inline bool HasState(UIState mask, UIState flag)
    {
        return (static_cast<uint8_t>(mask) & static_cast<uint8_t>(flag)) != 0;
    }

    struct UIPointerEvent
    {
        UIVec2 Position{ 0.0f, 0.0f };
        UIVec2 Delta{ 0.0f, 0.0f };
        UIVec2 ScrollDelta{ 0.0f, 0.0f };
        int Button = 0; // 1 = Left, 2 = Middle, 3 = Right
        uint16_t Modifiers = 0;
        bool Handled = false;
    };

    struct UIKeyEvent
    {
        int KeyCode = 0; // Cast to/from UIKey
        uint16_t Modifiers = 0;
        bool Repeat = false;
        bool Handled = false;
    };

    struct UIDragPayload
    {
        std::string Type;
        std::string Text;
        uint64_t UserId = 0;
        std::vector<uint64_t> Ids; // several items dragged together (a multi-selection); UserId is the one grabbed
    };

    // A notification shown at the bottom right (a toast): something that finished or failed -- saved, imported, built.
    enum class UINotificationSeverity : uint8_t
    {
        Info = 0,
        Success,
        Warning,
        Error
    };

    struct UINotification
    {
        UINotificationSeverity Severity = UINotificationSeverity::Info;
        std::string Title;      // one line ("Scene saved")
        std::string Message;    // optional detail under it, wrapped ("assets/themes/DefaultDark.nstyle")
        float DurationSeconds = 4.0f;
    };
}

#pragma once

#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include <NoxUI/NoxUI.h>

namespace NoxUI::Editor
{
    enum class EditorIcon : uint8_t
    {
        Undo,
        Redo,
        Save,
        Cook,
        Play,
        Pause,
        Stop,
        SkipStart,
        Loop,
        Keyframe,
        Animation,
        Data,
        Resources,
        Code,
        Design,
        ResetView,
        ZoomIn,
        ZoomOut,
        Sun,
        Moon,
        Duplicate,
        Trash,
        Layers,
        Plus,
        Palette,
        AlignLeft,
        AlignCenterH,
        AlignRight,
        AlignStretchH,
        AlignTop,
        AlignCenterV,
        AlignBottom,
        AlignStretchV,
        LayoutVStack,
        LayoutHStack,
        LayoutGrid,
        LayoutDock,
        LayoutCanvas,
        LayoutOverlay,
        LayoutScroll,
        LayoutSpacer,
        WidgetLabel,
        WidgetButton,
        WidgetInput,
        WidgetSlider,
        WidgetToggle,
        WidgetCheck,
        WidgetProgress,
        WidgetBadge,
        Fullscreen,
        ExitFullscreen,
        Interactivity,
        Lock,
        Video
    };

    inline EditorIcon IconForTag(std::string_view tag)
    {
        if (tag == "VStack")       return EditorIcon::LayoutVStack;
        if (tag == "HStack")       return EditorIcon::LayoutHStack;
        if (tag == "Grid")         return EditorIcon::LayoutGrid;
        if (tag == "DockPanel")    return EditorIcon::LayoutDock;
        if (tag == "Canvas")       return EditorIcon::LayoutCanvas;
        if (tag == "Overlay")      return EditorIcon::LayoutOverlay;
        if (tag == "ScrollView")   return EditorIcon::LayoutScroll;
        if (tag == "Spacer")       return EditorIcon::LayoutSpacer;
        if (tag == "Label")        return EditorIcon::WidgetLabel;
        if (tag == "Button")       return EditorIcon::WidgetButton;
        if (tag == "TextInput")    return EditorIcon::WidgetInput;
        if (tag == "Slider")       return EditorIcon::WidgetSlider;
        if (tag == "ToggleSwitch") return EditorIcon::WidgetToggle;
        if (tag == "CheckBox")     return EditorIcon::WidgetCheck;
        if (tag == "ProgressBar")  return EditorIcon::WidgetProgress;
        if (tag == "Badge")        return EditorIcon::WidgetBadge;
        if (tag == "Video")        return EditorIcon::Video;
        return EditorIcon::LayoutCanvas;
    }

    inline void IconLine(UIDrawList& dl, UIVec2 a, UIVec2 b, UIColor col, float lw)
    {
        dl.AddBezier(a, a + (b - a) * 0.33f, a + (b - a) * 0.67f, b, lw, col);
    }

    inline void IconRect(UIDrawList& dl, UIVec2 p0, UIVec2 p1, UIColor fill, float borderT = 0.0f, UIColor borderCol = { 0, 0, 0, 0 })
    {
        dl.AddRoundedRect(p0, p1, fill, glm::vec4(0.0f), borderT, borderCol);
    }

    inline void IconCircle(UIDrawList& dl, UIVec2 c, float rad, UIColor fill, float borderT = 0.0f, UIColor borderCol = { 0, 0, 0, 0 })
    {
        dl.AddRoundedRect({ c.x - rad, c.y - rad }, { c.x + rad, c.y + rad }, fill, glm::vec4(rad), borderT, borderCol);
    }

    inline void DrawEditorIcon(UIDrawList& dl, EditorIcon icon, UIVec2 c, float s, UIColor col)
    {
        const float r = s * 0.5f;
        const float lw = std::max(1.5f, s * 0.088f);
        const UIColor clear{ 0, 0, 0, 0 };
        const UIColor soft{ col.r, col.g, col.b, col.a * 0.25f };

        switch (icon)
        {
        case EditorIcon::Undo:
            IconLine(dl, { c.x + r * 0.68f, c.y + r * 0.38f }, { c.x + r * 0.68f, c.y - r * 0.22f }, col, lw);
            IconLine(dl, { c.x + r * 0.68f, c.y - r * 0.22f }, { c.x - r * 0.58f, c.y - r * 0.22f }, col, lw);
            IconLine(dl, { c.x - r * 0.58f, c.y - r * 0.22f }, { c.x - r * 0.12f, c.y - r * 0.66f }, col, lw);
            IconLine(dl, { c.x - r * 0.58f, c.y - r * 0.22f }, { c.x - r * 0.12f, c.y + r * 0.20f }, col, lw);
            break;
        case EditorIcon::Redo:
            IconLine(dl, { c.x - r * 0.68f, c.y + r * 0.38f }, { c.x - r * 0.68f, c.y - r * 0.22f }, col, lw);
            IconLine(dl, { c.x - r * 0.68f, c.y - r * 0.22f }, { c.x + r * 0.58f, c.y - r * 0.22f }, col, lw);
            IconLine(dl, { c.x + r * 0.58f, c.y - r * 0.22f }, { c.x + r * 0.12f, c.y - r * 0.66f }, col, lw);
            IconLine(dl, { c.x + r * 0.58f, c.y - r * 0.22f }, { c.x + r * 0.12f, c.y + r * 0.20f }, col, lw);
            break;
        case EditorIcon::Save:
            dl.AddRoundedRect({ c.x - r * 0.72f, c.y - r * 0.72f }, { c.x + r * 0.72f, c.y + r * 0.72f }, clear, glm::vec4(2.0f), lw, col);
            IconRect(dl, { c.x - r * 0.38f, c.y - r * 0.72f }, { c.x + r * 0.38f, c.y - r * 0.15f }, soft, lw * 0.85f, col);
            IconRect(dl, { c.x - r * 0.38f, c.y + r * 0.18f }, { c.x + r * 0.38f, c.y + r * 0.72f }, clear, lw * 0.85f, col);
            break;
        case EditorIcon::Cook:
            dl.AddRoundedRect({ c.x - r * 0.72f, c.y - r * 0.72f }, { c.x + r * 0.72f, c.y + r * 0.72f }, clear, glm::vec4(2.5f), lw, col);
            IconLine(dl, { c.x, c.y - r * 0.42f }, { c.x, c.y + r * 0.42f }, col, lw);
            IconLine(dl, { c.x - r * 0.42f, c.y }, { c.x + r * 0.42f, c.y }, col, lw);
            break;
        case EditorIcon::Play:
            IconLine(dl, { c.x - r * 0.38f, c.y - r * 0.60f }, { c.x + r * 0.60f, c.y }, col, lw * 1.15f);
            IconLine(dl, { c.x + r * 0.60f, c.y }, { c.x - r * 0.38f, c.y + r * 0.60f }, col, lw * 1.15f);
            IconLine(dl, { c.x - r * 0.38f, c.y + r * 0.60f }, { c.x - r * 0.38f, c.y - r * 0.60f }, col, lw * 1.15f);
            break;
        case EditorIcon::Pause:
            IconRect(dl, { c.x - r * 0.50f, c.y - r * 0.58f }, { c.x - r * 0.16f, c.y + r * 0.58f }, col);
            IconRect(dl, { c.x + r * 0.16f, c.y - r * 0.58f }, { c.x + r * 0.50f, c.y + r * 0.58f }, col);
            break;
        case EditorIcon::Stop:
            dl.AddRoundedRect({ c.x - r * 0.52f, c.y - r * 0.52f }, { c.x + r * 0.52f, c.y + r * 0.52f }, col, glm::vec4(2.0f));
            break;
        case EditorIcon::SkipStart:
            IconLine(dl, { c.x - r * 0.52f, c.y - r * 0.55f }, { c.x - r * 0.52f, c.y + r * 0.55f }, col, lw * 1.15f);
            IconLine(dl, { c.x + r * 0.48f, c.y - r * 0.55f }, { c.x - r * 0.25f, c.y }, col, lw * 1.1f);
            IconLine(dl, { c.x - r * 0.25f, c.y }, { c.x + r * 0.48f, c.y + r * 0.55f }, col, lw * 1.1f);
            IconLine(dl, { c.x + r * 0.48f, c.y + r * 0.55f }, { c.x + r * 0.48f, c.y - r * 0.55f }, col, lw * 1.1f);
            break;
        case EditorIcon::Loop:
            dl.AddRoundedRect({ c.x - r * 0.68f, c.y - r * 0.44f }, { c.x + r * 0.68f, c.y + r * 0.44f }, clear, glm::vec4(r * 0.35f), lw, col);
            IconLine(dl, { c.x + r * 0.28f, c.y - r * 0.72f }, { c.x + r * 0.58f, c.y - r * 0.44f }, col, lw);
            IconLine(dl, { c.x + r * 0.28f, c.y - r * 0.16f }, { c.x + r * 0.58f, c.y - r * 0.44f }, col, lw);
            break;
        case EditorIcon::Keyframe:
            IconLine(dl, { c.x, c.y - r * 0.68f }, { c.x + r * 0.68f, c.y }, col, lw * 1.15f);
            IconLine(dl, { c.x + r * 0.68f, c.y }, { c.x, c.y + r * 0.68f }, col, lw * 1.15f);
            IconLine(dl, { c.x, c.y + r * 0.68f }, { c.x - r * 0.68f, c.y }, col, lw * 1.15f);
            IconLine(dl, { c.x - r * 0.68f, c.y }, { c.x, c.y - r * 0.68f }, col, lw * 1.15f);
            break;
        case EditorIcon::Animation:
            dl.AddRoundedRect({ c.x - r * 0.72f, c.y - r * 0.60f }, { c.x + r * 0.72f, c.y + r * 0.66f }, clear, glm::vec4(2.0f), lw, col);
            IconLine(dl, { c.x - r * 0.72f, c.y - r * 0.20f }, { c.x + r * 0.72f, c.y - r * 0.20f }, col, lw);
            IconLine(dl, { c.x - r * 0.32f, c.y - r * 0.60f }, { c.x - r * 0.12f, c.y - r * 0.20f }, col, lw);
            IconLine(dl, { c.x + r * 0.16f, c.y - r * 0.60f }, { c.x + r * 0.36f, c.y - r * 0.20f }, col, lw);
            IconLine(dl, { c.x - r * 0.16f, c.y + r * 0.02f }, { c.x + r * 0.24f, c.y + r * 0.24f }, col, lw);
            IconLine(dl, { c.x + r * 0.24f, c.y + r * 0.24f }, { c.x - r * 0.16f, c.y + r * 0.46f }, col, lw);
            break;
        case EditorIcon::Data:
            dl.AddRoundedRect({ c.x - r * 0.66f, c.y - r * 0.72f }, { c.x + r * 0.66f, c.y - r * 0.26f }, soft, glm::vec4(r * 0.22f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.66f, c.y - r * 0.26f }, { c.x + r * 0.66f, c.y + r * 0.22f }, clear, glm::vec4(r * 0.18f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.66f, c.y + r * 0.22f }, { c.x + r * 0.66f, c.y + r * 0.72f }, clear, glm::vec4(r * 0.22f), lw, col);
            break;
        case EditorIcon::Resources:
            dl.AddRoundedRect({ c.x - r * 0.64f, c.y - r * 0.72f }, { c.x + r * 0.64f, c.y + r * 0.72f }, clear, glm::vec4(2.0f), lw, col);
            IconLine(dl, { c.x - r * 0.34f, c.y - r * 0.32f }, { c.x + r * 0.34f, c.y - r * 0.32f }, col, lw);
            IconLine(dl, { c.x - r * 0.34f, c.y }, { c.x + r * 0.34f, c.y }, col, lw);
            IconLine(dl, { c.x - r * 0.34f, c.y + r * 0.32f }, { c.x + r * 0.16f, c.y + r * 0.32f }, col, lw);
            break;
        case EditorIcon::Code:
            IconLine(dl, { c.x - r * 0.24f, c.y - r * 0.48f }, { c.x - r * 0.76f, c.y }, col, lw);
            IconLine(dl, { c.x - r * 0.76f, c.y }, { c.x - r * 0.24f, c.y + r * 0.48f }, col, lw);
            IconLine(dl, { c.x + r * 0.24f, c.y - r * 0.48f }, { c.x + r * 0.76f, c.y }, col, lw);
            IconLine(dl, { c.x + r * 0.76f, c.y }, { c.x + r * 0.24f, c.y + r * 0.48f }, col, lw);
            break;
        case EditorIcon::Design:
        case EditorIcon::LayoutCanvas:
            dl.AddRoundedRect({ c.x - r * 0.80f, c.y - r * 0.68f }, { c.x + r * 0.80f, c.y + r * 0.68f }, clear, glm::vec4(2.5f), lw, col);
            IconRect(dl, { c.x - r * 0.44f, c.y - r * 0.30f }, { c.x + r * 0.24f, c.y + r * 0.28f }, soft, lw, col);
            break;
        case EditorIcon::ResetView:
            dl.AddRoundedRect({ c.x - r * 0.72f, c.y - r * 0.72f }, { c.x + r * 0.72f, c.y + r * 0.72f }, clear, glm::vec4(2.0f), lw, col);
            IconRect(dl, { c.x - r * 0.22f, c.y - r * 0.22f }, { c.x + r * 0.22f, c.y + r * 0.22f }, col);
            break;
        case EditorIcon::ZoomIn:
            IconCircle(dl, { c.x - r * 0.12f, c.y - r * 0.12f }, r * 0.56f, clear, lw, col);
            IconLine(dl, { c.x + r * 0.28f, c.y + r * 0.28f }, { c.x + r * 0.76f, c.y + r * 0.76f }, col, lw * 1.1f);
            IconLine(dl, { c.x - r * 0.38f, c.y - r * 0.12f }, { c.x + r * 0.14f, c.y - r * 0.12f }, col, lw);
            IconLine(dl, { c.x - r * 0.12f, c.y - r * 0.38f }, { c.x - r * 0.12f, c.y + r * 0.14f }, col, lw);
            break;
        case EditorIcon::ZoomOut:
            IconCircle(dl, { c.x - r * 0.12f, c.y - r * 0.12f }, r * 0.56f, clear, lw, col);
            IconLine(dl, { c.x + r * 0.28f, c.y + r * 0.28f }, { c.x + r * 0.76f, c.y + r * 0.76f }, col, lw * 1.1f);
            IconLine(dl, { c.x - r * 0.38f, c.y - r * 0.12f }, { c.x + r * 0.14f, c.y - r * 0.12f }, col, lw);
            break;
        case EditorIcon::Sun:
            IconCircle(dl, c, r * 0.38f, clear, lw, col);
            for (int k = 0; k < 8; ++k)
            {
                const float a = static_cast<float>(k) * 0.785398f;
                const float cs = std::cos(a), sn = std::sin(a);
                IconLine(dl, { c.x + cs * r * 0.58f, c.y + sn * r * 0.58f }, { c.x + cs * r * 0.84f, c.y + sn * r * 0.84f }, col, lw * 0.9f);
            }
            break;
        case EditorIcon::Moon:
            IconCircle(dl, c, r * 0.62f, clear, lw, col);
            IconCircle(dl, { c.x + r * 0.24f, c.y - r * 0.18f }, r * 0.30f, soft);
            break;
        case EditorIcon::Duplicate:
            dl.AddRoundedRect({ c.x - r * 0.68f, c.y - r * 0.68f }, { c.x + r * 0.24f, c.y + r * 0.24f }, clear, glm::vec4(1.5f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.20f, c.y - r * 0.20f }, { c.x + r * 0.72f, c.y + r * 0.72f }, soft, glm::vec4(1.5f), lw, col);
            break;
        case EditorIcon::Trash:
            IconLine(dl, { c.x - r * 0.66f, c.y - r * 0.45f }, { c.x + r * 0.66f, c.y - r * 0.45f }, col, lw);
            dl.AddRoundedRect({ c.x - r * 0.48f, c.y - r * 0.45f }, { c.x + r * 0.48f, c.y + r * 0.72f }, clear, glm::vec4(1.5f), lw, col);
            IconLine(dl, { c.x - r * 0.26f, c.y - r * 0.74f }, { c.x + r * 0.26f, c.y - r * 0.74f }, col, lw);
            break;
        case EditorIcon::Layers:
            IconLine(dl, { c.x, c.y - r * 0.72f }, { c.x + r * 0.78f, c.y - r * 0.22f }, col, lw);
            IconLine(dl, { c.x + r * 0.78f, c.y - r * 0.22f }, { c.x, c.y + r * 0.26f }, col, lw);
            IconLine(dl, { c.x, c.y + r * 0.26f }, { c.x - r * 0.78f, c.y - r * 0.22f }, col, lw);
            IconLine(dl, { c.x - r * 0.78f, c.y - r * 0.22f }, { c.x, c.y - r * 0.72f }, col, lw);
            IconLine(dl, { c.x - r * 0.72f, c.y + r * 0.22f }, { c.x, c.y + r * 0.72f }, col, lw);
            IconLine(dl, { c.x, c.y + r * 0.72f }, { c.x + r * 0.72f, c.y + r * 0.22f }, col, lw);
            break;
        case EditorIcon::Plus:
            dl.AddRoundedRect({ c.x - r * 0.72f, c.y - r * 0.72f }, { c.x + r * 0.72f, c.y + r * 0.72f }, clear, glm::vec4(3.0f), lw, col);
            IconLine(dl, { c.x, c.y - r * 0.40f }, { c.x, c.y + r * 0.40f }, col, lw);
            IconLine(dl, { c.x - r * 0.40f, c.y }, { c.x + r * 0.40f, c.y }, col, lw);
            break;
        case EditorIcon::Palette:
            IconCircle(dl, c, r * 0.72f, clear, lw, col);
            IconCircle(dl, { c.x - r * 0.26f, c.y - r * 0.18f }, r * 0.15f, col);
            IconCircle(dl, { c.x + r * 0.20f, c.y - r * 0.26f }, r * 0.15f, col);
            IconCircle(dl, { c.x + r * 0.24f, c.y + r * 0.20f }, r * 0.15f, col);
            break;
        case EditorIcon::AlignLeft:
            IconLine(dl, { c.x - r * 0.72f, c.y - r * 0.74f }, { c.x - r * 0.72f, c.y + r * 0.74f }, col, lw);
            IconRect(dl, { c.x - r * 0.44f, c.y - r * 0.48f }, { c.x + r * 0.60f, c.y - r * 0.08f }, col);
            IconRect(dl, { c.x - r * 0.44f, c.y + r * 0.10f }, { c.x + r * 0.26f, c.y + r * 0.48f }, col);
            break;
        case EditorIcon::AlignCenterH:
            IconLine(dl, { c.x, c.y - r * 0.76f }, { c.x, c.y + r * 0.76f }, col, lw);
            IconRect(dl, { c.x - r * 0.56f, c.y - r * 0.48f }, { c.x + r * 0.56f, c.y - r * 0.08f }, col);
            IconRect(dl, { c.x - r * 0.36f, c.y + r * 0.10f }, { c.x + r * 0.36f, c.y + r * 0.48f }, col);
            break;
        case EditorIcon::AlignRight:
            IconLine(dl, { c.x + r * 0.72f, c.y - r * 0.74f }, { c.x + r * 0.72f, c.y + r * 0.74f }, col, lw);
            IconRect(dl, { c.x - r * 0.60f, c.y - r * 0.48f }, { c.x + r * 0.44f, c.y - r * 0.08f }, col);
            IconRect(dl, { c.x - r * 0.26f, c.y + r * 0.10f }, { c.x + r * 0.44f, c.y + r * 0.48f }, col);
            break;
        case EditorIcon::AlignStretchH:
        case EditorIcon::LayoutSpacer:
            IconLine(dl, { c.x - r * 0.72f, c.y - r * 0.72f }, { c.x - r * 0.72f, c.y + r * 0.72f }, col, lw);
            IconLine(dl, { c.x + r * 0.72f, c.y - r * 0.72f }, { c.x + r * 0.72f, c.y + r * 0.72f }, col, lw);
            IconLine(dl, { c.x - r * 0.44f, c.y }, { c.x + r * 0.44f, c.y }, col, lw * 1.1f);
            break;
        case EditorIcon::AlignTop:
            IconLine(dl, { c.x - r * 0.74f, c.y - r * 0.72f }, { c.x + r * 0.74f, c.y - r * 0.72f }, col, lw);
            IconRect(dl, { c.x - r * 0.48f, c.y - r * 0.44f }, { c.x - r * 0.08f, c.y + r * 0.60f }, col);
            IconRect(dl, { c.x + r * 0.10f, c.y - r * 0.44f }, { c.x + r * 0.48f, c.y + r * 0.26f }, col);
            break;
        case EditorIcon::AlignCenterV:
            IconLine(dl, { c.x - r * 0.76f, c.y }, { c.x + r * 0.76f, c.y }, col, lw);
            IconRect(dl, { c.x - r * 0.48f, c.y - r * 0.56f }, { c.x - r * 0.08f, c.y + r * 0.56f }, col);
            IconRect(dl, { c.x + r * 0.10f, c.y - r * 0.36f }, { c.x + r * 0.48f, c.y + r * 0.36f }, col);
            break;
        case EditorIcon::AlignBottom:
            IconLine(dl, { c.x - r * 0.74f, c.y + r * 0.72f }, { c.x + r * 0.74f, c.y + r * 0.72f }, col, lw);
            IconRect(dl, { c.x - r * 0.48f, c.y - r * 0.60f }, { c.x - r * 0.08f, c.y + r * 0.44f }, col);
            IconRect(dl, { c.x + r * 0.10f, c.y - r * 0.26f }, { c.x + r * 0.48f, c.y + r * 0.44f }, col);
            break;
        case EditorIcon::AlignStretchV:
            IconLine(dl, { c.x - r * 0.72f, c.y - r * 0.72f }, { c.x + r * 0.72f, c.y - r * 0.72f }, col, lw);
            IconLine(dl, { c.x - r * 0.72f, c.y + r * 0.72f }, { c.x + r * 0.72f, c.y + r * 0.72f }, col, lw);
            IconRect(dl, { c.x - r * 0.26f, c.y - r * 0.44f }, { c.x + r * 0.26f, c.y + r * 0.44f }, col);
            break;
        case EditorIcon::LayoutVStack:
            dl.AddRoundedRect({ c.x - r * 0.76f, c.y - r * 0.74f }, { c.x + r * 0.76f, c.y - r * 0.26f }, soft, glm::vec4(2.0f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.76f, c.y - r * 0.14f }, { c.x + r * 0.76f, c.y + r * 0.26f }, clear, glm::vec4(2.0f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.76f, c.y + r * 0.36f }, { c.x + r * 0.76f, c.y + r * 0.76f }, clear, glm::vec4(2.0f), lw, col);
            break;
        case EditorIcon::LayoutHStack:
            dl.AddRoundedRect({ c.x - r * 0.76f, c.y - r * 0.74f }, { c.x - r * 0.26f, c.y + r * 0.74f }, soft, glm::vec4(2.0f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.14f, c.y - r * 0.74f }, { c.x + r * 0.26f, c.y + r * 0.74f }, clear, glm::vec4(2.0f), lw, col);
            dl.AddRoundedRect({ c.x + r * 0.36f, c.y - r * 0.74f }, { c.x + r * 0.76f, c.y + r * 0.74f }, clear, glm::vec4(2.0f), lw, col);
            break;
        case EditorIcon::LayoutGrid:
            IconRect(dl, { c.x - r * 0.76f, c.y - r * 0.76f }, { c.x - r * 0.08f, c.y - r * 0.08f }, soft, lw, col);
            IconRect(dl, { c.x + r * 0.08f, c.y - r * 0.76f }, { c.x + r * 0.76f, c.y - r * 0.08f }, clear, lw, col);
            IconRect(dl, { c.x - r * 0.76f, c.y + r * 0.08f }, { c.x - r * 0.08f, c.y + r * 0.76f }, clear, lw, col);
            IconRect(dl, { c.x + r * 0.08f, c.y + r * 0.08f }, { c.x + r * 0.76f, c.y + r * 0.76f }, soft, lw, col);
            break;
        case EditorIcon::LayoutDock:
            dl.AddRoundedRect({ c.x - r * 0.78f, c.y - r * 0.72f }, { c.x + r * 0.78f, c.y + r * 0.72f }, clear, glm::vec4(2.0f), lw, col);
            IconRect(dl, { c.x - r * 0.78f, c.y - r * 0.72f }, { c.x + r * 0.78f, c.y - r * 0.26f }, soft);
            IconLine(dl, { c.x - r * 0.78f, c.y - r * 0.26f }, { c.x + r * 0.78f, c.y - r * 0.26f }, col, lw);
            IconLine(dl, { c.x - r * 0.20f, c.y - r * 0.26f }, { c.x - r * 0.20f, c.y + r * 0.72f }, col, lw);
            break;
        case EditorIcon::LayoutOverlay:
            dl.AddRoundedRect({ c.x - r * 0.76f, c.y - r * 0.72f }, { c.x + r * 0.30f, c.y + r * 0.30f }, clear, glm::vec4(2.0f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.24f, c.y - r * 0.24f }, { c.x + r * 0.78f, c.y + r * 0.74f }, soft, glm::vec4(2.0f), lw, col);
            break;
        case EditorIcon::LayoutScroll:
            dl.AddRoundedRect({ c.x - r * 0.76f, c.y - r * 0.74f }, { c.x + r * 0.42f, c.y + r * 0.74f }, clear, glm::vec4(2.0f), lw, col);
            IconLine(dl, { c.x + r * 0.72f, c.y - r * 0.70f }, { c.x + r * 0.72f, c.y + r * 0.70f }, soft, lw * 1.4f);
            IconLine(dl, { c.x + r * 0.72f, c.y - r * 0.44f }, { c.x + r * 0.72f, c.y + r * 0.16f }, col, lw * 1.5f);
            break;
        case EditorIcon::WidgetLabel:
            IconLine(dl, { c.x - r * 0.62f, c.y - r * 0.64f }, { c.x + r * 0.62f, c.y - r * 0.64f }, col, lw * 1.2f);
            IconLine(dl, { c.x, c.y - r * 0.64f }, { c.x, c.y + r * 0.68f }, col, lw * 1.2f);
            IconLine(dl, { c.x - r * 0.26f, c.y + r * 0.68f }, { c.x + r * 0.26f, c.y + r * 0.68f }, col, lw);
            break;
        case EditorIcon::WidgetButton:
            dl.AddRoundedRect({ c.x - r * 0.84f, c.y - r * 0.48f }, { c.x + r * 0.84f, c.y + r * 0.48f }, soft, glm::vec4(4.0f), lw, col);
            IconLine(dl, { c.x - r * 0.40f, c.y }, { c.x + r * 0.40f, c.y }, col, lw);
            break;
        case EditorIcon::WidgetInput:
            dl.AddRoundedRect({ c.x - r * 0.84f, c.y - r * 0.48f }, { c.x + r * 0.84f, c.y + r * 0.48f }, clear, glm::vec4(2.5f), lw, col);
            IconLine(dl, { c.x - r * 0.42f, c.y - r * 0.26f }, { c.x - r * 0.42f, c.y + r * 0.26f }, col, lw);
            break;
        case EditorIcon::WidgetSlider:
            IconLine(dl, { c.x - r * 0.84f, c.y }, { c.x + r * 0.84f, c.y }, col, lw);
            IconCircle(dl, { c.x + r * 0.18f, c.y }, r * 0.34f, col);
            break;
        case EditorIcon::WidgetToggle:
            dl.AddRoundedRect({ c.x - r * 0.84f, c.y - r * 0.44f }, { c.x + r * 0.84f, c.y + r * 0.44f }, clear, glm::vec4(r * 0.44f), lw, col);
            IconCircle(dl, { c.x + r * 0.36f, c.y }, r * 0.28f, col);
            break;
        case EditorIcon::WidgetCheck:
            dl.AddRoundedRect({ c.x - r * 0.68f, c.y - r * 0.68f }, { c.x + r * 0.68f, c.y + r * 0.68f }, clear, glm::vec4(3.0f), lw, col);
            IconLine(dl, { c.x - r * 0.36f, c.y + r * 0.04f }, { c.x - r * 0.06f, c.y + r * 0.34f }, col, lw * 1.1f);
            IconLine(dl, { c.x - r * 0.06f, c.y + r * 0.34f }, { c.x + r * 0.40f, c.y - r * 0.28f }, col, lw * 1.1f);
            break;
        case EditorIcon::WidgetProgress:
            dl.AddRoundedRect({ c.x - r * 0.84f, c.y - r * 0.34f }, { c.x + r * 0.84f, c.y + r * 0.34f }, clear, glm::vec4(3.0f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.78f, c.y - r * 0.26f }, { c.x + r * 0.18f, c.y + r * 0.26f }, col, glm::vec4(2.0f));
            break;
        case EditorIcon::WidgetBadge:
            dl.AddRoundedRect({ c.x - r * 0.80f, c.y - r * 0.44f }, { c.x + r * 0.80f, c.y + r * 0.44f }, soft, glm::vec4(r * 0.44f), lw, col);
            IconCircle(dl, { c.x - r * 0.34f, c.y }, r * 0.14f, col);
            break;
        case EditorIcon::Fullscreen:
            // Four crisp outward corner brackets
            IconLine(dl, { c.x - r * 0.74f, c.y - r * 0.30f }, { c.x - r * 0.74f, c.y - r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x - r * 0.74f, c.y - r * 0.74f }, { c.x - r * 0.30f, c.y - r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.30f, c.y - r * 0.74f }, { c.x + r * 0.74f, c.y - r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.74f, c.y - r * 0.74f }, { c.x + r * 0.74f, c.y - r * 0.30f }, col, lw * 1.05f);
            IconLine(dl, { c.x - r * 0.74f, c.y + r * 0.30f }, { c.x - r * 0.74f, c.y + r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x - r * 0.74f, c.y + r * 0.74f }, { c.x - r * 0.30f, c.y + r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.30f, c.y + r * 0.74f }, { c.x + r * 0.74f, c.y + r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.74f, c.y + r * 0.74f }, { c.x + r * 0.74f, c.y + r * 0.30f }, col, lw * 1.05f);
            break;
        case EditorIcon::ExitFullscreen:
            // Four crisp inward corner brackets
            IconLine(dl, { c.x - r * 0.74f, c.y - r * 0.28f }, { c.x - r * 0.28f, c.y - r * 0.28f }, col, lw * 1.05f);
            IconLine(dl, { c.x - r * 0.28f, c.y - r * 0.28f }, { c.x - r * 0.28f, c.y - r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.28f, c.y - r * 0.74f }, { c.x + r * 0.28f, c.y - r * 0.28f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.28f, c.y - r * 0.28f }, { c.x + r * 0.74f, c.y - r * 0.28f }, col, lw * 1.05f);
            IconLine(dl, { c.x - r * 0.74f, c.y + r * 0.28f }, { c.x - r * 0.28f, c.y + r * 0.28f }, col, lw * 1.05f);
            IconLine(dl, { c.x - r * 0.28f, c.y + r * 0.28f }, { c.x - r * 0.28f, c.y + r * 0.74f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.28f, c.y + r * 0.74f }, { c.x + r * 0.28f, c.y + r * 0.28f }, col, lw * 1.05f);
            IconLine(dl, { c.x + r * 0.28f, c.y + r * 0.28f }, { c.x + r * 0.74f, c.y + r * 0.28f }, col, lw * 1.05f);
            break;
        case EditorIcon::Interactivity:
            // Crisp lightning bolt (Noesis Studio Interactivity icon)
            IconLine(dl, { c.x + r * 0.14f, c.y - r * 0.78f }, { c.x - r * 0.42f, c.y + r * 0.04f }, col, lw * 1.2f);
            IconLine(dl, { c.x - r * 0.42f, c.y + r * 0.04f }, { c.x + r * 0.08f, c.y + r * 0.04f }, col, lw * 1.2f);
            IconLine(dl, { c.x + r * 0.08f, c.y + r * 0.04f }, { c.x - r * 0.16f, c.y + r * 0.78f }, col, lw * 1.2f);
            IconLine(dl, { c.x - r * 0.16f, c.y + r * 0.78f }, { c.x + r * 0.44f, c.y - r * 0.08f }, col, lw * 1.2f);
            IconLine(dl, { c.x + r * 0.44f, c.y - r * 0.08f }, { c.x - r * 0.04f, c.y - r * 0.08f }, col, lw * 1.2f);
            break;
        case EditorIcon::Lock:
            dl.AddRoundedRect({ c.x - r * 0.54f, c.y - r * 0.06f }, { c.x + r * 0.54f, c.y + r * 0.72f }, soft, glm::vec4(2.0f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.34f, c.y - r * 0.68f }, { c.x + r * 0.34f, c.y - r * 0.02f }, clear, glm::vec4(r * 0.32f), lw, col);
            break;
        case EditorIcon::Video:
            dl.AddRoundedRect({ c.x - r * 0.76f, c.y - r * 0.54f }, { c.x + r * 0.76f, c.y + r * 0.54f }, clear, glm::vec4(2.5f), lw, col);
            IconLine(dl, { c.x - r * 0.22f, c.y - r * 0.30f }, { c.x + r * 0.32f, c.y }, col, lw * 1.15f);
            IconLine(dl, { c.x + r * 0.32f, c.y }, { c.x - r * 0.22f, c.y + r * 0.30f }, col, lw * 1.15f);
            IconLine(dl, { c.x - r * 0.22f, c.y + r * 0.30f }, { c.x - r * 0.22f, c.y - r * 0.30f }, col, lw * 1.15f);
            break;
        }
    }

    // Flat, borderless Noesis-style icon button (HitTestMode::Self so EVERY toolbar/rail/align button is clickable!).
    class StudioIconButton final : public UIElement
    {
    public:
        const std::type_info& StateHashClass() const override { return typeid(StudioIconButton); }
        EditorIcon Icon = EditorIcon::Design;
        bool Active = false;
        std::function<void()> OnClick;

        StudioIconButton(EditorIcon icon, std::string tooltip, std::function<void()> onClick, bool active = false, float size = 30.0f)
            : Icon(icon), Active(active), OnClick(std::move(onClick))
        {
            Tooltip = std::move(tooltip);
            WidthMode = UISizeMode::Fixed;
            HeightMode = UISizeMode::Fixed;
            FixedSize = { size, size };
            DrawBackground = false;
            HitTestMode = UIHitTestMode::Self;
            Focusable = true;
        }

        UICursorShape GetCursorShape(const UIVec2&) const override { return IsEnabled() ? UICursorShape::Hand : UICursorShape::Default; }

        bool OnPointerDown(const UIPointerEvent& e) override
        {
            if (!IsEnabled() || e.Button != UIMouseButton::Left) return false;
            m_Pressed = true;
            return true;
        }

        bool OnPointerUp(const UIPointerEvent& e) override
        {
            if (!IsEnabled() || e.Button != UIMouseButton::Left) return false;
            const bool fire = m_Pressed && GetBounds().Contains(e.Position);
            m_Pressed = false;
            if (fire && OnClick) OnClick();
            return true;
        }

        void OnPaint(UIDrawList& dl, const UITheme& theme) override
        {
            const UIRect& b = GetBounds();
            const bool enabled = IsEnabled();
            const bool hovered = enabled && HasState(GetState(), UIState::Hovered);
            const UIColor accent = theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f });
            const UIColor surf2 = theme.GetToken("Surface2", { 0.216f, 0.216f, 0.231f, 1.0f });
            const UIColor text = theme.GetToken("Text", { 0.918f, 0.918f, 0.937f, 1.0f });
            const UIColor muted = theme.GetToken("TextMuted", { 0.650f, 0.650f, 0.690f, 1.0f });

            if (enabled && Active)
                dl.AddRoundedRect(b.Min, b.Max, { accent.r, accent.g, accent.b, 0.24f }, glm::vec4(4.0f), 1.0f, { accent.r, accent.g, accent.b, 0.78f });
            else if (hovered)
                dl.AddRoundedRect(b.Min, b.Max, surf2, glm::vec4(4.0f));

            const UIColor icCol = !enabled
                ? UIColor{ muted.r, muted.g, muted.b, 0.30f }
                : (Active ? accent : (hovered ? text : muted));
            DrawEditorIcon(dl, Icon, b.Center(), std::min(b.Width(), b.Height()) * 0.66f, icCol);
        }

        void HashState(UIStateHasher& h) const override
        {
            UIElement::HashState(h);
            h(static_cast<uint8_t>(Icon), Active, m_Pressed, IsEnabled());
        }

    private:
        bool m_Pressed = false;
    };

    // Pure Noesis Studio Add Element icon item: ZERO boxy button border at rest, large 28px crisp icon + label below.
    // Supports BOTH click-to-insert AND drag-and-drop directly onto the Viewport!
    class PaletteTileButton final : public UIElement
    {
    public:
        const std::type_info& StateHashClass() const override { return typeid(PaletteTileButton); }
        EditorIcon Icon = EditorIcon::WidgetButton;
        std::string TagName;
        std::string Label;
        std::function<void()> OnClick;

        PaletteTileButton(EditorIcon icon, std::string tagName, std::string displayLabel, std::function<void()> onClick)
            : Icon(icon), TagName(std::move(tagName)), Label(std::move(displayLabel)), OnClick(std::move(onClick))
        {
            WidthMode = UISizeMode::Fill;
            HeightMode = UISizeMode::Fixed;
            FixedSize = { 54.0f, 62.0f };
            DrawBackground = false;
            HitTestMode = UIHitTestMode::Self;
            Focusable = true;
            Tooltip = "Click or drag to add " + TagName;
            OnDragStart = [tag = TagName]() -> std::optional<UIDragPayload>
            {
                UIDragPayload p{};
                p.Type = "ADD_ELEMENT";
                p.Text = tag;
                return p;
            };
        }

        UICursorShape GetCursorShape(const UIVec2&) const override { return UICursorShape::Hand; }

        bool OnPointerDown(const UIPointerEvent& e) override
        {
            if (e.Button != UIMouseButton::Left) return false;
            m_Pressed = true;
            return true;
        }

        bool OnPointerUp(const UIPointerEvent& e) override
        {
            if (e.Button != UIMouseButton::Left) return false;
            const bool fire = m_Pressed && GetBounds().Contains(e.Position);
            m_Pressed = false;
            if (fire && OnClick) OnClick();
            return true;
        }

        void OnPaint(UIDrawList& dl, const UITheme& theme) override
        {
            const UIRect& b = GetBounds();
            const bool hovered = HasState(GetState(), UIState::Hovered);
            const UIColor surf2 = theme.GetToken("Surface2", { 0.216f, 0.216f, 0.231f, 1.0f });
            const UIColor accent = theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f });
            const UIColor text = theme.GetToken("Text", { 0.918f, 0.918f, 0.937f, 1.0f });
            const UIColor muted = theme.GetToken("TextMuted", { 0.650f, 0.650f, 0.690f, 1.0f });

            // NO button border/box at rest — pure icon like Noesis Studio; soft highlight only on hover!
            if (hovered)
                dl.AddRoundedRect(b.Min, b.Max, surf2, glm::vec4(6.0f));

            const float cx = b.Center().x;
            DrawEditorIcon(dl, Icon, { cx, b.Min.y + 21.0f }, 27.0f, hovered ? accent : text);

            const float fs = 14.5f;
            const UIVec2 tsz = UILabel::MeasureText(Label, nullptr, fs);
            dl.PushClipRect({ b.Min.x + 1.0f, b.Min.y + 36.0f }, { b.Max.x - 1.0f, b.Max.y - 1.0f });
            dl.AddText(Label, nullptr, { cx - tsz.x * 0.5f, b.Min.y + 40.0f }, fs, hovered ? text : muted);
            dl.PopClipRect();
        }

        void HashState(UIStateHasher& h) const override
        {
            UIElement::HashState(h);
            h(static_cast<uint8_t>(Icon), TagName, Label, m_Pressed);
        }

    private:
        bool m_Pressed = false;
    };
}

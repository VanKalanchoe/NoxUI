#pragma once

#include <functional>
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
        WidgetBadge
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
        const float lw = std::max(1.35f, s * 0.105f);
        const UIColor clear{ 0, 0, 0, 0 };
        const UIColor soft{ col.r, col.g, col.b, col.a * 0.30f };

        switch (icon)
        {
        case EditorIcon::Undo:
            IconLine(dl, { c.x + r * 0.65f, c.y + r * 0.35f }, { c.x + r * 0.65f, c.y - r * 0.25f }, col, lw);
            IconLine(dl, { c.x + r * 0.65f, c.y - r * 0.25f }, { c.x - r * 0.55f, c.y - r * 0.25f }, col, lw);
            IconLine(dl, { c.x - r * 0.55f, c.y - r * 0.25f }, { c.x - r * 0.10f, c.y - r * 0.65f }, col, lw);
            IconLine(dl, { c.x - r * 0.55f, c.y - r * 0.25f }, { c.x - r * 0.10f, c.y + r * 0.15f }, col, lw);
            break;
        case EditorIcon::Redo:
            IconLine(dl, { c.x - r * 0.65f, c.y + r * 0.35f }, { c.x - r * 0.65f, c.y - r * 0.25f }, col, lw);
            IconLine(dl, { c.x - r * 0.65f, c.y - r * 0.25f }, { c.x + r * 0.55f, c.y - r * 0.25f }, col, lw);
            IconLine(dl, { c.x + r * 0.55f, c.y - r * 0.25f }, { c.x + r * 0.10f, c.y - r * 0.65f }, col, lw);
            IconLine(dl, { c.x + r * 0.55f, c.y - r * 0.25f }, { c.x + r * 0.10f, c.y + r * 0.15f }, col, lw);
            break;
        case EditorIcon::Save:
            dl.AddRoundedRect({ c.x - r * 0.7f, c.y - r * 0.7f }, { c.x + r * 0.7f, c.y + r * 0.7f }, clear, glm::vec4(2.0f), lw, col);
            IconRect(dl, { c.x - r * 0.35f, c.y - r * 0.7f }, { c.x + r * 0.35f, c.y - r * 0.15f }, soft, lw * 0.8f, col);
            IconRect(dl, { c.x - r * 0.35f, c.y + r * 0.20f }, { c.x + r * 0.35f, c.y + r * 0.7f }, clear, lw * 0.8f, col);
            break;
        case EditorIcon::Cook:
            dl.AddRoundedRect({ c.x - r * 0.7f, c.y - r * 0.7f }, { c.x + r * 0.7f, c.y + r * 0.7f }, clear, glm::vec4(2.5f), lw, col);
            IconLine(dl, { c.x, c.y - r * 0.38f }, { c.x, c.y + r * 0.38f }, col, lw);
            IconLine(dl, { c.x - r * 0.38f, c.y }, { c.x + r * 0.38f, c.y }, col, lw);
            break;
        case EditorIcon::Play:
            IconLine(dl, { c.x - r * 0.35f, c.y - r * 0.55f }, { c.x + r * 0.55f, c.y }, col, lw * 1.15f);
            IconLine(dl, { c.x + r * 0.55f, c.y }, { c.x - r * 0.35f, c.y + r * 0.55f }, col, lw * 1.15f);
            IconLine(dl, { c.x - r * 0.35f, c.y + r * 0.55f }, { c.x - r * 0.35f, c.y - r * 0.55f }, col, lw * 1.15f);
            break;
        case EditorIcon::Code:
            IconLine(dl, { c.x - r * 0.25f, c.y - r * 0.45f }, { c.x - r * 0.72f, c.y }, col, lw);
            IconLine(dl, { c.x - r * 0.72f, c.y }, { c.x - r * 0.25f, c.y + r * 0.45f }, col, lw);
            IconLine(dl, { c.x + r * 0.25f, c.y - r * 0.45f }, { c.x + r * 0.72f, c.y }, col, lw);
            IconLine(dl, { c.x + r * 0.72f, c.y }, { c.x + r * 0.25f, c.y + r * 0.45f }, col, lw);
            break;
        case EditorIcon::Design:
        case EditorIcon::LayoutCanvas:
            dl.AddRoundedRect({ c.x - r * 0.75f, c.y - r * 0.62f }, { c.x + r * 0.75f, c.y + r * 0.62f }, clear, glm::vec4(2.0f), lw, col);
            IconRect(dl, { c.x - r * 0.38f, c.y - r * 0.26f }, { c.x + r * 0.22f, c.y + r * 0.26f }, soft, lw * 0.8f, col);
            break;
        case EditorIcon::ResetView:
            dl.AddRoundedRect({ c.x - r * 0.68f, c.y - r * 0.68f }, { c.x + r * 0.68f, c.y + r * 0.68f }, clear, glm::vec4(2.0f), lw, col);
            IconRect(dl, { c.x - r * 0.20f, c.y - r * 0.20f }, { c.x + r * 0.20f, c.y + r * 0.20f }, col);
            break;
        case EditorIcon::ZoomIn:
            IconCircle(dl, { c.x - r * 0.1f, c.y - r * 0.1f }, r * 0.52f, clear, lw, col);
            IconLine(dl, { c.x + r * 0.3f, c.y + r * 0.3f }, { c.x + r * 0.72f, c.y + r * 0.72f }, col, lw);
            IconLine(dl, { c.x - r * 0.35f, c.y - r * 0.1f }, { c.x + r * 0.15f, c.y - r * 0.1f }, col, lw * 0.9f);
            IconLine(dl, { c.x - r * 0.1f, c.y - r * 0.35f }, { c.x - r * 0.1f, c.y + r * 0.15f }, col, lw * 0.9f);
            break;
        case EditorIcon::ZoomOut:
            IconCircle(dl, { c.x - r * 0.1f, c.y - r * 0.1f }, r * 0.52f, clear, lw, col);
            IconLine(dl, { c.x + r * 0.3f, c.y + r * 0.3f }, { c.x + r * 0.72f, c.y + r * 0.72f }, col, lw);
            IconLine(dl, { c.x - r * 0.35f, c.y - r * 0.1f }, { c.x + r * 0.15f, c.y - r * 0.1f }, col, lw * 0.9f);
            break;
        case EditorIcon::Sun:
            IconCircle(dl, c, r * 0.36f, clear, lw, col);
            for (int k = 0; k < 8; ++k)
            {
                const float a = static_cast<float>(k) * 0.785398f;
                const float cs = std::cos(a), sn = std::sin(a);
                IconLine(dl, { c.x + cs * r * 0.56f, c.y + sn * r * 0.56f }, { c.x + cs * r * 0.80f, c.y + sn * r * 0.80f }, col, lw * 0.9f);
            }
            break;
        case EditorIcon::Moon:
            IconCircle(dl, c, r * 0.58f, clear, lw, col);
            IconCircle(dl, { c.x + r * 0.24f, c.y - r * 0.18f }, r * 0.28f, soft);
            break;
        case EditorIcon::Duplicate:
            dl.AddRoundedRect({ c.x - r * 0.65f, c.y - r * 0.65f }, { c.x + r * 0.22f, c.y + r * 0.22f }, clear, glm::vec4(1.5f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.18f, c.y - r * 0.18f }, { c.x + r * 0.68f, c.y + r * 0.68f }, soft, glm::vec4(1.5f), lw, col);
            break;
        case EditorIcon::Trash:
            IconLine(dl, { c.x - r * 0.62f, c.y - r * 0.45f }, { c.x + r * 0.62f, c.y - r * 0.45f }, col, lw);
            dl.AddRoundedRect({ c.x - r * 0.46f, c.y - r * 0.45f }, { c.x + r * 0.46f, c.y + r * 0.68f }, clear, glm::vec4(1.5f), lw, col);
            IconLine(dl, { c.x - r * 0.24f, c.y - r * 0.72f }, { c.x + r * 0.24f, c.y - r * 0.72f }, col, lw);
            break;
        case EditorIcon::Layers:
            IconLine(dl, { c.x, c.y - r * 0.68f }, { c.x + r * 0.75f, c.y - r * 0.20f }, col, lw);
            IconLine(dl, { c.x + r * 0.75f, c.y - r * 0.20f }, { c.x, c.y + r * 0.25f }, col, lw);
            IconLine(dl, { c.x, c.y + r * 0.25f }, { c.x - r * 0.75f, c.y - r * 0.20f }, col, lw);
            IconLine(dl, { c.x - r * 0.75f, c.y - r * 0.20f }, { c.x, c.y - r * 0.68f }, col, lw);
            IconLine(dl, { c.x - r * 0.68f, c.y + r * 0.22f }, { c.x, c.y + r * 0.68f }, col, lw);
            IconLine(dl, { c.x, c.y + r * 0.68f }, { c.x + r * 0.68f, c.y + r * 0.22f }, col, lw);
            break;
        case EditorIcon::Plus:
            dl.AddRoundedRect({ c.x - r * 0.68f, c.y - r * 0.68f }, { c.x + r * 0.68f, c.y + r * 0.68f }, clear, glm::vec4(2.5f), lw, col);
            IconLine(dl, { c.x, c.y - r * 0.36f }, { c.x, c.y + r * 0.36f }, col, lw);
            IconLine(dl, { c.x - r * 0.36f, c.y }, { c.x + r * 0.36f, c.y }, col, lw);
            break;
        case EditorIcon::Palette:
            IconCircle(dl, c, r * 0.68f, clear, lw, col);
            IconCircle(dl, { c.x - r * 0.25f, c.y - r * 0.18f }, r * 0.14f, col);
            IconCircle(dl, { c.x + r * 0.18f, c.y - r * 0.25f }, r * 0.14f, col);
            IconCircle(dl, { c.x + r * 0.24f, c.y + r * 0.18f }, r * 0.14f, col);
            break;
        case EditorIcon::AlignLeft:
            IconLine(dl, { c.x - r * 0.68f, c.y - r * 0.70f }, { c.x - r * 0.68f, c.y + r * 0.70f }, col, lw);
            IconRect(dl, { c.x - r * 0.42f, c.y - r * 0.45f }, { c.x + r * 0.55f, c.y - r * 0.08f }, col);
            IconRect(dl, { c.x - r * 0.42f, c.y + r * 0.10f }, { c.x + r * 0.22f, c.y + r * 0.45f }, col);
            break;
        case EditorIcon::AlignCenterH:
            IconLine(dl, { c.x, c.y - r * 0.72f }, { c.x, c.y + r * 0.72f }, col, lw);
            IconRect(dl, { c.x - r * 0.52f, c.y - r * 0.45f }, { c.x + r * 0.52f, c.y - r * 0.08f }, col);
            IconRect(dl, { c.x - r * 0.34f, c.y + r * 0.10f }, { c.x + r * 0.34f, c.y + r * 0.45f }, col);
            break;
        case EditorIcon::AlignRight:
            IconLine(dl, { c.x + r * 0.68f, c.y - r * 0.70f }, { c.x + r * 0.68f, c.y + r * 0.70f }, col, lw);
            IconRect(dl, { c.x - r * 0.55f, c.y - r * 0.45f }, { c.x + r * 0.42f, c.y - r * 0.08f }, col);
            IconRect(dl, { c.x - r * 0.22f, c.y + r * 0.10f }, { c.x + r * 0.42f, c.y + r * 0.45f }, col);
            break;
        case EditorIcon::AlignStretchH:
        case EditorIcon::LayoutSpacer:
            IconLine(dl, { c.x - r * 0.68f, c.y - r * 0.68f }, { c.x - r * 0.68f, c.y + r * 0.68f }, col, lw);
            IconLine(dl, { c.x + r * 0.68f, c.y - r * 0.68f }, { c.x + r * 0.68f, c.y + r * 0.68f }, col, lw);
            IconLine(dl, { c.x - r * 0.40f, c.y }, { c.x + r * 0.40f, c.y }, col, lw);
            break;
        case EditorIcon::AlignTop:
            IconLine(dl, { c.x - r * 0.70f, c.y - r * 0.68f }, { c.x + r * 0.70f, c.y - r * 0.68f }, col, lw);
            IconRect(dl, { c.x - r * 0.45f, c.y - r * 0.42f }, { c.x - r * 0.08f, c.y + r * 0.55f }, col);
            IconRect(dl, { c.x + r * 0.10f, c.y - r * 0.42f }, { c.x + r * 0.45f, c.y + r * 0.22f }, col);
            break;
        case EditorIcon::AlignCenterV:
            IconLine(dl, { c.x - r * 0.72f, c.y }, { c.x + r * 0.72f, c.y }, col, lw);
            IconRect(dl, { c.x - r * 0.45f, c.y - r * 0.52f }, { c.x - r * 0.08f, c.y + r * 0.52f }, col);
            IconRect(dl, { c.x + r * 0.10f, c.y - r * 0.34f }, { c.x + r * 0.45f, c.y + r * 0.34f }, col);
            break;
        case EditorIcon::AlignBottom:
            IconLine(dl, { c.x - r * 0.70f, c.y + r * 0.68f }, { c.x + r * 0.70f, c.y + r * 0.68f }, col, lw);
            IconRect(dl, { c.x - r * 0.45f, c.y - r * 0.55f }, { c.x - r * 0.08f, c.y + r * 0.42f }, col);
            IconRect(dl, { c.x + r * 0.10f, c.y - r * 0.22f }, { c.x + r * 0.45f, c.y + r * 0.42f }, col);
            break;
        case EditorIcon::AlignStretchV:
            IconLine(dl, { c.x - r * 0.68f, c.y - r * 0.68f }, { c.x + r * 0.68f, c.y - r * 0.68f }, col, lw);
            IconLine(dl, { c.x - r * 0.68f, c.y + r * 0.68f }, { c.x + r * 0.68f, c.y + r * 0.68f }, col, lw);
            IconRect(dl, { c.x - r * 0.24f, c.y - r * 0.42f }, { c.x + r * 0.24f, c.y + r * 0.42f }, col);
            break;
        case EditorIcon::LayoutVStack:
            dl.AddRoundedRect({ c.x - r * 0.70f, c.y - r * 0.68f }, { c.x + r * 0.70f, c.y - r * 0.24f }, soft, glm::vec4(1.5f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.70f, c.y - r * 0.14f }, { c.x + r * 0.70f, c.y + r * 0.24f }, clear, glm::vec4(1.5f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.70f, c.y + r * 0.34f }, { c.x + r * 0.70f, c.y + r * 0.70f }, clear, glm::vec4(1.5f), lw, col);
            break;
        case EditorIcon::LayoutHStack:
            dl.AddRoundedRect({ c.x - r * 0.70f, c.y - r * 0.68f }, { c.x - r * 0.26f, c.y + r * 0.68f }, soft, glm::vec4(1.5f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.14f, c.y - r * 0.68f }, { c.x + r * 0.24f, c.y + r * 0.68f }, clear, glm::vec4(1.5f), lw, col);
            dl.AddRoundedRect({ c.x + r * 0.34f, c.y - r * 0.68f }, { c.x + r * 0.70f, c.y + r * 0.68f }, clear, glm::vec4(1.5f), lw, col);
            break;
        case EditorIcon::LayoutGrid:
            IconRect(dl, { c.x - r * 0.68f, c.y - r * 0.68f }, { c.x - r * 0.08f, c.y - r * 0.08f }, soft, lw, col);
            IconRect(dl, { c.x + r * 0.08f, c.y - r * 0.68f }, { c.x + r * 0.68f, c.y - r * 0.08f }, clear, lw, col);
            IconRect(dl, { c.x - r * 0.68f, c.y + r * 0.08f }, { c.x - r * 0.08f, c.y + r * 0.68f }, clear, lw, col);
            IconRect(dl, { c.x + r * 0.08f, c.y + r * 0.08f }, { c.x + r * 0.68f, c.y + r * 0.68f }, soft, lw, col);
            break;
        case EditorIcon::LayoutDock:
            dl.AddRoundedRect({ c.x - r * 0.72f, c.y - r * 0.66f }, { c.x + r * 0.72f, c.y + r * 0.66f }, clear, glm::vec4(1.5f), lw, col);
            IconRect(dl, { c.x - r * 0.72f, c.y - r * 0.66f }, { c.x + r * 0.72f, c.y - r * 0.24f }, soft);
            IconLine(dl, { c.x - r * 0.72f, c.y - r * 0.24f }, { c.x + r * 0.72f, c.y - r * 0.24f }, col, lw);
            IconLine(dl, { c.x - r * 0.20f, c.y - r * 0.24f }, { c.x - r * 0.20f, c.y + r * 0.66f }, col, lw);
            break;
        case EditorIcon::LayoutOverlay:
            dl.AddRoundedRect({ c.x - r * 0.70f, c.y - r * 0.65f }, { c.x + r * 0.28f, c.y + r * 0.28f }, clear, glm::vec4(1.5f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.22f, c.y - r * 0.22f }, { c.x + r * 0.72f, c.y + r * 0.68f }, soft, glm::vec4(1.5f), lw, col);
            break;
        case EditorIcon::LayoutScroll:
            dl.AddRoundedRect({ c.x - r * 0.70f, c.y - r * 0.68f }, { c.x + r * 0.40f, c.y + r * 0.68f }, clear, glm::vec4(1.5f), lw, col);
            IconLine(dl, { c.x + r * 0.66f, c.y - r * 0.64f }, { c.x + r * 0.66f, c.y + r * 0.64f }, soft, lw * 1.4f);
            IconLine(dl, { c.x + r * 0.66f, c.y - r * 0.42f }, { c.x + r * 0.66f, c.y + r * 0.14f }, col, lw * 1.5f);
            break;
        case EditorIcon::WidgetLabel:
            IconLine(dl, { c.x - r * 0.56f, c.y - r * 0.58f }, { c.x + r * 0.56f, c.y - r * 0.58f }, col, lw * 1.15f);
            IconLine(dl, { c.x, c.y - r * 0.58f }, { c.x, c.y + r * 0.64f }, col, lw * 1.15f);
            IconLine(dl, { c.x - r * 0.22f, c.y + r * 0.64f }, { c.x + r * 0.22f, c.y + r * 0.64f }, col, lw);
            break;
        case EditorIcon::WidgetButton:
            dl.AddRoundedRect({ c.x - r * 0.78f, c.y - r * 0.44f }, { c.x + r * 0.78f, c.y + r * 0.44f }, soft, glm::vec4(3.5f), lw, col);
            IconLine(dl, { c.x - r * 0.36f, c.y }, { c.x + r * 0.36f, c.y }, col, lw);
            break;
        case EditorIcon::WidgetInput:
            dl.AddRoundedRect({ c.x - r * 0.78f, c.y - r * 0.44f }, { c.x + r * 0.78f, c.y + r * 0.44f }, clear, glm::vec4(2.0f), lw, col);
            IconLine(dl, { c.x - r * 0.38f, c.y - r * 0.24f }, { c.x - r * 0.38f, c.y + r * 0.24f }, col, lw);
            break;
        case EditorIcon::WidgetSlider:
            IconLine(dl, { c.x - r * 0.78f, c.y }, { c.x + r * 0.78f, c.y }, col, lw);
            IconCircle(dl, { c.x + r * 0.16f, c.y }, r * 0.30f, col);
            break;
        case EditorIcon::WidgetToggle:
            dl.AddRoundedRect({ c.x - r * 0.78f, c.y - r * 0.40f }, { c.x + r * 0.78f, c.y + r * 0.40f }, clear, glm::vec4(r * 0.40f), lw, col);
            IconCircle(dl, { c.x + r * 0.34f, c.y }, r * 0.24f, col);
            break;
        case EditorIcon::WidgetCheck:
            dl.AddRoundedRect({ c.x - r * 0.62f, c.y - r * 0.62f }, { c.x + r * 0.62f, c.y + r * 0.62f }, clear, glm::vec4(2.5f), lw, col);
            IconLine(dl, { c.x - r * 0.32f, c.y + r * 0.02f }, { c.x - r * 0.06f, c.y + r * 0.30f }, col, lw);
            IconLine(dl, { c.x - r * 0.06f, c.y + r * 0.30f }, { c.x + r * 0.36f, c.y - r * 0.26f }, col, lw);
            break;
        case EditorIcon::WidgetProgress:
            dl.AddRoundedRect({ c.x - r * 0.78f, c.y - r * 0.32f }, { c.x + r * 0.78f, c.y + r * 0.32f }, clear, glm::vec4(2.5f), lw, col);
            dl.AddRoundedRect({ c.x - r * 0.74f, c.y - r * 0.26f }, { c.x + r * 0.16f, c.y + r * 0.26f }, col, glm::vec4(2.0f));
            break;
        case EditorIcon::WidgetBadge:
            dl.AddRoundedRect({ c.x - r * 0.74f, c.y - r * 0.40f }, { c.x + r * 0.74f, c.y + r * 0.40f }, soft, glm::vec4(r * 0.40f), lw, col);
            IconCircle(dl, { c.x - r * 0.32f, c.y }, r * 0.12f, col);
            break;
        }
    }

    // Flat, borderless Noesis-style icon button (transparent at rest, illuminates on hover or active).
    class StudioIconButton final : public UIElement
    {
    public:
        const std::type_info& StateHashClass() const override { return typeid(StudioIconButton); }
        EditorIcon Icon = EditorIcon::Design;
        bool Active = false;
        std::function<void()> OnClick;

        StudioIconButton(EditorIcon icon, std::string tooltip, std::function<void()> onClick, bool active = false, float size = 28.0f)
            : Icon(icon), Active(active), OnClick(std::move(onClick))
        {
            Tooltip = std::move(tooltip);
            WidthMode = UISizeMode::Fixed;
            HeightMode = UISizeMode::Fixed;
            FixedSize = { size, size };
            DrawBackground = false;
            Focusable = true;
        }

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
            const UIColor accent = theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f });
            const UIColor surf2 = theme.GetToken("Surface2", { 0.216f, 0.216f, 0.231f, 1.0f });
            const UIColor text = theme.GetToken("Text", { 0.918f, 0.918f, 0.937f, 1.0f });
            const UIColor muted = theme.GetToken("TextMuted", { 0.650f, 0.650f, 0.690f, 1.0f });

            if (Active)
                dl.AddRoundedRect(b.Min, b.Max, { accent.r, accent.g, accent.b, 0.24f }, glm::vec4(4.0f), 1.0f, { accent.r, accent.g, accent.b, 0.75f });
            else if (hovered)
                dl.AddRoundedRect(b.Min, b.Max, surf2, glm::vec4(4.0f));

            const UIColor icCol = Active ? accent : (hovered ? text : muted);
            DrawEditorIcon(dl, Icon, b.Center(), std::min(b.Width(), b.Height()) * 0.56f, icCol);
        }

        void HashState(UIStateHasher& h) const override
        {
            UIElement::HashState(h);
            h(static_cast<uint8_t>(Icon), Active, m_Pressed);
        }

    private:
        bool m_Pressed = false;
    };

    // Noesis Studio-style vertical Add Element tile: large 24px crisp icon on top, readable label underneath.
    class PaletteTileButton final : public UIElement
    {
    public:
        const std::type_info& StateHashClass() const override { return typeid(PaletteTileButton); }
        EditorIcon Icon = EditorIcon::WidgetButton;
        std::string Label;
        std::function<void()> OnClick;

        PaletteTileButton(EditorIcon icon, std::string label, std::function<void()> onClick)
            : Icon(icon), Label(std::move(label)), OnClick(std::move(onClick))
        {
            WidthMode = UISizeMode::Fill;
            HeightMode = UISizeMode::Fixed;
            FixedSize = { 72.0f, 62.0f };
            DrawBackground = false;
            Focusable = true;
            Tooltip = "Add " + Label;
        }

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
            const UIColor surf1 = theme.GetToken("Surface1", { 0.169f, 0.169f, 0.180f, 1.0f });
            const UIColor surf2 = theme.GetToken("Surface2", { 0.216f, 0.216f, 0.231f, 1.0f });
            const UIColor border = theme.GetToken("Border", { 0.220f, 0.220f, 0.239f, 1.0f });
            const UIColor accent = theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f });
            const UIColor text = theme.GetToken("Text", { 0.918f, 0.918f, 0.937f, 1.0f });
            const UIColor muted = theme.GetToken("TextMuted", { 0.650f, 0.650f, 0.690f, 1.0f });

            if (hovered)
                dl.AddRoundedRect(b.Min, b.Max, surf2, glm::vec4(5.0f), 1.0f, accent);
            else
                dl.AddRoundedRect(b.Min, b.Max, { surf1.r, surf1.g, surf1.b, 0.45f }, glm::vec4(5.0f), 1.0f, { border.r, border.g, border.b, 0.45f });

            const float cx = b.Center().x;
            DrawEditorIcon(dl, Icon, { cx, b.Min.y + 23.0f }, 22.0f, hovered ? accent : text);

            const float fs = 11.5f;
            const UIVec2 tsz = UILabel::MeasureText(Label, nullptr, fs);
            dl.PushClipRect({ b.Min.x + 2.0f, b.Min.y + 38.0f }, { b.Max.x - 2.0f, b.Max.y - 2.0f });
            dl.AddText(Label, nullptr, { cx - tsz.x * 0.5f, b.Min.y + 42.0f }, fs, hovered ? text : muted);
            dl.PopClipRect();
        }

        void HashState(UIStateHasher& h) const override
        {
            UIElement::HashState(h);
            h(static_cast<uint8_t>(Icon), Label, m_Pressed);
        }

    private:
        bool m_Pressed = false;
    };
}

#pragma once

#include <cmath>
#include <functional>
#include <string>

#include <NoxUI/NoxUI.h>

namespace NoxUI::Editor
{
    enum class EditorIcon : uint8_t
    {
        Undo = 0,
        Redo,
        Save,
        Cook,
        Play,
        Design,
        Code,
        Sun,
        Moon,
        Plus,
        Trash,
        Duplicate,
        ResetView,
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
        WidgetButton,
        WidgetLabel,
        WidgetSlider,
        WidgetInput,
        WidgetToggle,
        WidgetCheck,
        WidgetProgress,
        WidgetBadge
    };

    inline void DrawEditorIcon(UIDrawList& dl, EditorIcon icon, const UIVec2& center, float size, const UIColor& col)
    {
        const float r = size * 0.44f;
        const float t = 1.45f;
        auto seg = [&](UIVec2 a, UIVec2 b, float thick = 1.45f) { Icons::DrawSegment(dl, a, b, thick, col); };
        auto box = [&](UIVec2 mn, UIVec2 mx, float rad = 1.5f, float border = 1.3f, bool filled = false)
        {
            dl.AddRoundedRect(mn, mx, filled ? col : UIColor{ 0, 0, 0, 0 }, glm::vec4(rad), filled ? 0.0f : border, col);
        };

        switch (icon)
        {
        case EditorIcon::Undo:
            seg({ center.x - r, center.y - r * 0.25f }, { center.x + r * 0.4f, center.y - r * 0.25f }, t);
            seg({ center.x + r * 0.4f, center.y - r * 0.25f }, { center.x + r * 0.7f, center.y + r * 0.45f }, t);
            seg({ center.x + r * 0.7f, center.y + r * 0.45f }, { center.x - r * 0.2f, center.y + r * 0.45f }, t);
            seg({ center.x - r, center.y - r * 0.25f }, { center.x - r * 0.4f, center.y - r * 0.75f }, t);
            seg({ center.x - r, center.y - r * 0.25f }, { center.x - r * 0.4f, center.y + r * 0.25f }, t);
            break;
        case EditorIcon::Redo:
            seg({ center.x + r, center.y - r * 0.25f }, { center.x - r * 0.4f, center.y - r * 0.25f }, t);
            seg({ center.x - r * 0.4f, center.y - r * 0.25f }, { center.x - r * 0.7f, center.y + r * 0.45f }, t);
            seg({ center.x - r * 0.7f, center.y + r * 0.45f }, { center.x + r * 0.2f, center.y + r * 0.45f }, t);
            seg({ center.x + r, center.y - r * 0.25f }, { center.x + r * 0.4f, center.y - r * 0.75f }, t);
            seg({ center.x + r, center.y - r * 0.25f }, { center.x + r * 0.4f, center.y + r * 0.25f }, t);
            break;
        case EditorIcon::Save:
            box(center - UIVec2(r), center + UIVec2(r), 2.0f);
            box({ center.x - r * 0.55f, center.y - r }, { center.x + r * 0.45f, center.y - r * 0.15f }, 1.0f);
            box({ center.x - r * 0.5f, center.y + r * 0.2f }, { center.x + r * 0.5f, center.y + r }, 1.0f);
            break;
        case EditorIcon::Cook:
            box(center - UIVec2(r * 0.9f), center + UIVec2(r * 0.9f), 2.0f);
            seg({ center.x - r * 0.45f, center.y }, { center.x + r * 0.45f, center.y }, t);
            seg({ center.x, center.y - r * 0.45f }, { center.x, center.y + r * 0.45f }, t);
            break;
        case EditorIcon::Play:
            seg({ center.x - r * 0.55f, center.y - r * 0.8f }, { center.x + r * 0.8f, center.y }, t);
            seg({ center.x + r * 0.8f, center.y }, { center.x - r * 0.55f, center.y + r * 0.8f }, t);
            seg({ center.x - r * 0.55f, center.y + r * 0.8f }, { center.x - r * 0.55f, center.y - r * 0.8f }, t);
            break;
        case EditorIcon::Design:
            box(center - UIVec2(r * 0.75f), center + UIVec2(r * 0.75f), 1.0f);
            box(center - UIVec2(r), center - UIVec2(r * 0.45f), 1.0f, 0.0f, true);
            box(center + UIVec2(r * 0.45f), center + UIVec2(r), 1.0f, 0.0f, true);
            break;
        case EditorIcon::Code:
            seg({ center.x - r * 0.35f, center.y - r * 0.6f }, { center.x - r * 0.9f, center.y }, t);
            seg({ center.x - r * 0.9f, center.y }, { center.x - r * 0.35f, center.y + r * 0.6f }, t);
            seg({ center.x + r * 0.35f, center.y - r * 0.6f }, { center.x + r * 0.9f, center.y }, t);
            seg({ center.x + r * 0.9f, center.y }, { center.x + r * 0.35f, center.y + r * 0.6f }, t);
            break;
        case EditorIcon::Sun:
            box(center - UIVec2(r * 0.45f), center + UIVec2(r * 0.45f), r * 0.45f, 1.4f, false);
            for (int i = 0; i < 8; ++i)
            {
                const float a = static_cast<float>(i) * 0.785398f;
                seg(center + UIVec2(std::cos(a), std::sin(a)) * (r * 0.72f),
                    center + UIVec2(std::cos(a), std::sin(a)) * r, 1.2f);
            }
            break;
        case EditorIcon::Moon:
            box(center - UIVec2(r * 0.75f), center + UIVec2(r * 0.75f), r * 0.75f, 1.4f, false);
            break;
        case EditorIcon::Plus:
            seg({ center.x - r * 0.8f, center.y }, { center.x + r * 0.8f, center.y }, t);
            seg({ center.x, center.y - r * 0.8f }, { center.x, center.y + r * 0.8f }, t);
            break;
        case EditorIcon::Trash:
            seg({ center.x - r * 0.85f, center.y - r * 0.55f }, { center.x + r * 0.85f, center.y - r * 0.55f }, t);
            box({ center.x - r * 0.65f, center.y - r * 0.55f }, { center.x + r * 0.65f, center.y + r * 0.9f }, 1.5f);
            seg({ center.x - r * 0.25f, center.y - r * 0.9f }, { center.x + r * 0.25f, center.y - r * 0.9f }, t);
            break;
        case EditorIcon::Duplicate:
            box({ center.x - r * 0.85f, center.y - r * 0.85f }, { center.x + r * 0.35f, center.y + r * 0.35f }, 1.5f);
            box({ center.x - r * 0.35f, center.y - r * 0.35f }, { center.x + r * 0.85f, center.y + r * 0.85f }, 1.5f);
            break;
        case EditorIcon::ResetView:
            box(center - UIVec2(r * 0.85f), center + UIVec2(r * 0.85f), 2.0f);
            box(center - UIVec2(r * 0.25f), center + UIVec2(r * 0.25f), 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignLeft:
            seg({ center.x - r, center.y - r }, { center.x - r, center.y + r }, 1.6f);
            box({ center.x - r * 0.65f, center.y - r * 0.55f }, { center.x + r * 0.85f, center.y - r * 0.1f }, 1.0f, 0.0f, true);
            box({ center.x - r * 0.65f, center.y + r * 0.15f }, { center.x + r * 0.35f, center.y + r * 0.6f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignCenterH:
            seg({ center.x, center.y - r }, { center.x, center.y + r }, 1.4f);
            box({ center.x - r * 0.8f, center.y - r * 0.55f }, { center.x + r * 0.8f, center.y - r * 0.1f }, 1.0f, 0.0f, true);
            box({ center.x - r * 0.5f, center.y + r * 0.15f }, { center.x + r * 0.5f, center.y + r * 0.6f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignRight:
            seg({ center.x + r, center.y - r }, { center.x + r, center.y + r }, 1.6f);
            box({ center.x - r * 0.85f, center.y - r * 0.55f }, { center.x + r * 0.65f, center.y - r * 0.1f }, 1.0f, 0.0f, true);
            box({ center.x - r * 0.35f, center.y + r * 0.15f }, { center.x + r * 0.65f, center.y + r * 0.6f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignStretchH:
            seg({ center.x - r, center.y - r }, { center.x - r, center.y + r }, 1.5f);
            seg({ center.x + r, center.y - r }, { center.x + r, center.y + r }, 1.5f);
            box({ center.x - r * 0.65f, center.y - r * 0.3f }, { center.x + r * 0.65f, center.y + r * 0.3f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignTop:
            seg({ center.x - r, center.y - r }, { center.x + r, center.y - r }, 1.6f);
            box({ center.x - r * 0.55f, center.y - r * 0.65f }, { center.x - r * 0.1f, center.y + r * 0.85f }, 1.0f, 0.0f, true);
            box({ center.x + r * 0.15f, center.y - r * 0.65f }, { center.x + r * 0.6f, center.y + r * 0.35f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignCenterV:
            seg({ center.x - r, center.y }, { center.x + r, center.y }, 1.4f);
            box({ center.x - r * 0.55f, center.y - r * 0.8f }, { center.x - r * 0.1f, center.y + r * 0.8f }, 1.0f, 0.0f, true);
            box({ center.x + r * 0.15f, center.y - r * 0.5f }, { center.x + r * 0.6f, center.y + r * 0.5f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignBottom:
            seg({ center.x - r, center.y + r }, { center.x + r, center.y + r }, 1.6f);
            box({ center.x - r * 0.55f, center.y - r * 0.85f }, { center.x - r * 0.1f, center.y + r * 0.65f }, 1.0f, 0.0f, true);
            box({ center.x + r * 0.15f, center.y - r * 0.35f }, { center.x + r * 0.6f, center.y + r * 0.65f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::AlignStretchV:
            seg({ center.x - r, center.y - r }, { center.x + r, center.y - r }, 1.5f);
            seg({ center.x - r, center.y + r }, { center.x + r, center.y + r }, 1.5f);
            box({ center.x - r * 0.3f, center.y - r * 0.65f }, { center.x + r * 0.3f, center.y + r * 0.65f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::LayoutVStack:
            box({ center.x - r, center.y - r }, { center.x + r, center.y - r * 0.25f }, 1.5f);
            box({ center.x - r, center.y + r * 0.25f }, { center.x + r, center.y + r }, 1.5f);
            break;
        case EditorIcon::LayoutHStack:
            box({ center.x - r, center.y - r }, { center.x - r * 0.25f, center.y + r }, 1.5f);
            box({ center.x + r * 0.25f, center.y - r }, { center.x + r, center.y + r }, 1.5f);
            break;
        case EditorIcon::LayoutGrid:
            box({ center.x - r, center.y - r }, { center.x - r * 0.15f, center.y - r * 0.15f }, 1.0f);
            box({ center.x + r * 0.15f, center.y - r }, { center.x + r, center.y - r * 0.15f }, 1.0f);
            box({ center.x - r, center.y + r * 0.15f }, { center.x - r * 0.15f, center.y + r }, 1.0f);
            box({ center.x + r * 0.15f, center.y + r * 0.15f }, { center.x + r, center.y + r }, 1.0f);
            break;
        case EditorIcon::LayoutDock:
            box(center - UIVec2(r), center + UIVec2(r), 1.5f);
            seg({ center.x - r, center.y - r * 0.35f }, { center.x + r, center.y - r * 0.35f }, 1.2f);
            seg({ center.x - r * 0.35f, center.y - r * 0.35f }, { center.x - r * 0.35f, center.y + r }, 1.2f);
            break;
        case EditorIcon::LayoutCanvas:
            box(center - UIVec2(r), center + UIVec2(r), 1.5f);
            box({ center.x - r * 0.35f, center.y - r * 0.35f }, { center.x + r * 0.45f, center.y + r * 0.45f }, 1.0f, 0.0f, true);
            break;
        case EditorIcon::LayoutOverlay:
            box({ center.x - r, center.y - r }, { center.x + r * 0.35f, center.y + r * 0.35f }, 1.5f);
            box({ center.x - r * 0.35f, center.y - r * 0.35f }, { center.x + r, center.y + r }, 1.5f);
            break;
        case EditorIcon::WidgetButton:
            box({ center.x - r, center.y - r * 0.55f }, { center.x + r, center.y + r * 0.55f }, 3.0f);
            seg({ center.x - r * 0.45f, center.y }, { center.x + r * 0.45f, center.y }, 1.4f);
            break;
        case EditorIcon::WidgetLabel:
            seg({ center.x - r * 0.8f, center.y - r * 0.75f }, { center.x + r * 0.8f, center.y - r * 0.75f }, 1.6f);
            seg({ center.x, center.y - r * 0.75f }, { center.x, center.y + r * 0.85f }, 1.6f);
            break;
        case EditorIcon::WidgetSlider:
            seg({ center.x - r, center.y }, { center.x + r, center.y }, 1.4f);
            box({ center.x - r * 0.2f, center.y - r * 0.45f }, { center.x + r * 0.4f, center.y + r * 0.45f }, 3.0f, 0.0f, true);
            break;
        case EditorIcon::WidgetInput:
            box({ center.x - r, center.y - r * 0.55f }, { center.x + r, center.y + r * 0.55f }, 2.0f);
            seg({ center.x - r * 0.5f, center.y - r * 0.3f }, { center.x - r * 0.5f, center.y + r * 0.3f }, 1.4f);
            break;
        case EditorIcon::WidgetToggle:
            box({ center.x - r, center.y - r * 0.5f }, { center.x + r, center.y + r * 0.5f }, r * 0.5f);
            box({ center.x + r * 0.1f, center.y - r * 0.3f }, { center.x + r * 0.7f, center.y + r * 0.3f }, r * 0.3f, 0.0f, true);
            break;
        case EditorIcon::WidgetCheck:
            box(center - UIVec2(r * 0.85f), center + UIVec2(r * 0.85f), 2.0f);
            Icons::DrawCheckmark(dl, center - UIVec2(r * 0.85f), center + UIVec2(r * 0.85f), col, 1.5f);
            break;
        case EditorIcon::WidgetProgress:
            box({ center.x - r, center.y - r * 0.4f }, { center.x + r, center.y + r * 0.4f }, 3.0f);
            box({ center.x - r, center.y - r * 0.4f }, { center.x + r * 0.2f, center.y + r * 0.4f }, 3.0f, 0.0f, true);
            break;
        case EditorIcon::WidgetBadge:
            box({ center.x - r, center.y - r * 0.45f }, { center.x + r, center.y + r * 0.45f }, r * 0.45f, 0.0f, true);
            break;
        }
    }

    // Sleek square icon button for toolbars & alignment bars.
    class StudioIconButton : public UIElement
    {
    public:
        NOXUI_STATE_HASH(StudioIconButton)
        StudioIconButton(EditorIcon icon, std::string tooltip, std::function<void()> onClick, bool active = false)
            : Icon(icon), Active(active), OnClick(std::move(onClick))
        {
            Tooltip = std::move(tooltip);
            StyleClass = "Button";
            DrawBackground = true;
            HitTestMode = UIHitTestMode::Self;
            Focusable = true;
            WidthMode = UISizeMode::Fixed;
            HeightMode = UISizeMode::Fixed;
            FixedSize = { 26.0f, 26.0f };
        }

        EditorIcon Icon = EditorIcon::Design;
        bool Active = false;
        std::function<void()> OnClick;

        bool OnPointerUp(const UIPointerEvent& e) override
        {
            if (e.Button == UIMouseButton::Left && IsEnabled() && GetBounds().Contains(e.Position) && OnClick)
            {
                OnClick();
                return true;
            }
            return UIElement::OnPointerUp(e);
        }

    protected:
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override
        {
            const UIRect& b = GetBounds();
            const bool hovered = HasState(GetState(), UIState::Hovered);
            const UIColor accent = theme.GetToken("Accent", { 0.231f, 0.510f, 0.965f, 1.0f });
            const UIColor bg = Active
                ? UIColor{ accent.r, accent.g, accent.b, 0.24f }
                : (hovered ? theme.GetToken("Surface2", { 0.141f, 0.165f, 0.220f, 1.0f }) : UIColor{ 0, 0, 0, 0 });
            const UIColor border = Active ? accent : UIColor{ 0, 0, 0, 0 };
            if (bg.a > 0.001f || border.a > 0.001f)
                drawList.AddRoundedRect(b.Min, b.Max, bg, glm::vec4(4.0f), Active ? 1.0f : 0.0f, border);

            const UIColor iconCol = Active ? accent : (hovered ? theme.GetToken("Text", { 0.92f, 0.94f, 0.98f, 1.0f })
                                                               : theme.GetToken("TextMuted", { 0.56f, 0.61f, 0.70f, 1.0f }));
            DrawEditorIcon(drawList, Icon, b.Center(), 14.0f, iconCol);
        }
    };

    inline void StudioIconButton::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Icon, Active);
    }

    // Compact icon + label tile for the Insert Palette.
    class PaletteTileButton : public UIElement
    {
    public:
        NOXUI_STATE_HASH(PaletteTileButton)
        PaletteTileButton(EditorIcon icon, std::string label, std::function<void()> onClick)
            : Icon(icon), Label(std::move(label)), OnClick(std::move(onClick))
        {
            DrawBackground = false;
            HitTestMode = UIHitTestMode::Self;
            Focusable = true;
            HeightMode = UISizeMode::Fixed;
            FixedSize = { 0.0f, 28.0f };
        }

        EditorIcon Icon = EditorIcon::WidgetButton;
        std::string Label;
        std::function<void()> OnClick;

        bool OnPointerUp(const UIPointerEvent& e) override
        {
            if (e.Button == UIMouseButton::Left && IsEnabled() && GetBounds().Contains(e.Position) && OnClick)
            {
                OnClick();
                return true;
            }
            return UIElement::OnPointerUp(e);
        }

    protected:
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override
        {
            const UIRect& b = GetBounds();
            const bool hovered = HasState(GetState(), UIState::Hovered);
            const bool pressed = HasState(GetState(), UIState::Pressed);
            const UIColor bg = pressed ? theme.GetToken("Accent", { 0.23f, 0.51f, 0.96f, 0.3f })
                                       : (hovered ? theme.GetToken("Surface2") : theme.GetToken("Surface1"));
            const UIColor border = hovered ? theme.GetToken("Accent") : theme.GetToken("Border");
            drawList.AddRoundedRect(b.Min, b.Max, bg, glm::vec4(4.0f), 1.0f, border);

            const UIColor iconCol = hovered ? theme.GetToken("Accent") : theme.GetToken("TextMuted");
            DrawEditorIcon(drawList, Icon, { b.Min.x + 15.0f, b.Center().y }, 13.0f, iconCol);
            const UIVec2 ts = UILabel::MeasureText(Label, nullptr, 12.5f);
            drawList.AddText(Label, nullptr, { b.Min.x + 28.0f, b.Min.y + (b.Height() - ts.y) * 0.5f }, 12.5f, theme.GetToken("Text"));
        }
    };

    inline void PaletteTileButton::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Icon, Label);
    }
}

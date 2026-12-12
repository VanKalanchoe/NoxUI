#pragma once

#include <initializer_list>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Layout/UIGroupBox.h"
#include "NoxUI/Layout/UILayout.h"
#include "NoxUI/Layout/UIWrapBox.h"
#include "NoxUI/Widgets/UIButton.h"
#include "NoxUI/Widgets/UICheckBox.h"
#include "NoxUI/Widgets/UILabel.h"
#include "NoxUI/Widgets/UIMenu.h"
#include "NoxUI/Widgets/UIScrollView.h"
#include "NoxUI/Widgets/UISeparator.h"
#include "NoxUI/Widgets/UISlider.h"
#include "NoxUI/Widgets/UITextInput.h"

namespace NoxUI
{
    // Zero-overhead fluent wrapper around Ref<T> for declarative UI construction.
    template <typename T>
    class UIWidget
    {
    public:
        explicit UIWidget(Ref<T> element) : m_Element(std::move(element)) {}

        T* operator->() const { return m_Element.get(); }
        T& operator*() const { return *m_Element; }
        const Ref<T>& Get() const { return m_Element; }

        template <typename U, typename = std::enable_if_t<std::is_base_of_v<U, T>>>
        operator Ref<U>() const { return Ref<U>(m_Element); }

        UIWidget& Padding(float all) { m_Element->Padding = UIThickness::All(all); return *this; }
        UIWidget& Padding(float h, float v) { m_Element->Padding = UIThickness::Symmetric(h, v); return *this; }
        UIWidget& Padding(const UIThickness& t) { m_Element->Padding = t; return *this; }

        UIWidget& Margin(float all) { m_Element->Margin = UIThickness::All(all); return *this; }
        UIWidget& Margin(float h, float v) { m_Element->Margin = UIThickness::Symmetric(h, v); return *this; }
        UIWidget& Margin(const UIThickness& t) { m_Element->Margin = t; return *this; }

        UIWidget& Fill(float weight = 1.0f)
        {
            m_Element->WidthMode = UISizeMode::Fill;
            m_Element->HeightMode = UISizeMode::Fill;
            m_Element->FlexWeight = weight;
            return *this;
        }

        UIWidget& FillWidth(float weight = 1.0f)
        {
            m_Element->WidthMode = UISizeMode::Fill;
            m_Element->FlexWeight = weight;
            return *this;
        }

        UIWidget& FillHeight(float weight = 1.0f)
        {
            m_Element->HeightMode = UISizeMode::Fill;
            m_Element->FlexWeight = weight;
            return *this;
        }

        UIWidget& FixedSize(float w, float h)
        {
            m_Element->WidthMode = UISizeMode::Fixed;
            m_Element->HeightMode = UISizeMode::Fixed;
            m_Element->FixedSize = { w, h };
            return *this;
        }

        UIWidget& MinSize(float w, float h) { m_Element->MinSize = { w, h }; return *this; }
        UIWidget& MaxSize(float w, float h) { m_Element->MaxSize = { w, h }; return *this; }

        UIWidget& Align(UIAlignment h, UIAlignment v) { m_Element->HAlign = h; m_Element->VAlign = v; return *this; }
        UIWidget& HAlign(UIAlignment h) { m_Element->HAlign = h; return *this; }
        UIWidget& VAlign(UIAlignment v) { m_Element->VAlign = v; return *this; }
        UIWidget& Center() { m_Element->HAlign = UIAlignment::Center; m_Element->VAlign = UIAlignment::Center; return *this; }

        // Attached layout properties (UIGrid, UIDockPanel, UICanvas)
        UIWidget& GridCell(uint32_t row, uint32_t col, uint32_t rowSpan = 1, uint32_t colSpan = 1)
        {
            m_Element->GridRow = row;
            m_Element->GridColumn = col;
            m_Element->GridRowSpan = rowSpan;
            m_Element->GridColumnSpan = colSpan;
            return *this;
        }
        UIWidget& Dock(UIDock dock) { m_Element->Dock = dock; return *this; }
        UIWidget& Anchor(UIAnchorPreset preset, const UIThickness& offsets = {})
        {
            m_Element->SetAnchorPreset(preset, offsets);
            return *this;
        }

        // A leading SVG icon ("<set>:<icon>") on a widget that has one (UIButton).
        UIWidget& Icon(std::string iconName)
            requires requires(T& t) { t.Icon = std::string{}; }
        {
            m_Element->Icon = std::move(iconName);
            return *this;
        }
        // No icon from the default icon resolver (a button that shows a value, such as an asset picker).
        UIWidget& NoAutoIcon()
            requires requires(T& t) { t.AutoIcon = false; }
        {
            m_Element->AutoIcon = false;
            return *this;
        }

        // Styling: classes & per-element inline overrides
        UIWidget& Style(std::string styleClass, std::string variant = {})
        {
            m_Element->StyleClass = std::move(styleClass);
            m_Element->StyleVariant = std::move(variant);
            return *this;
        }
        UIWidget& Classes(std::initializer_list<std::string> classes)
        {
            m_Element->StyleClasses.assign(classes.begin(), classes.end());
            return *this;
        }
        UIWidget& AddClass(std::string cls)
        {
            m_Element->StyleClasses.push_back(std::move(cls));
            return *this;
        }
        UIWidget& Bg(const UIColor& color)
        {
            m_Element->DrawBackground = true;
            m_Element->InlineStyle.FillColor = color;
            m_Element->InlineStyle.FillToken.clear();
            return *this;
        }
        UIWidget& Bg(std::string_view token)
        {
            m_Element->DrawBackground = true;
            m_Element->InlineStyle.FillToken = std::string(token);
            m_Element->InlineStyle.FillColor.reset();
            return *this;
        }
        UIWidget& Border(float thickness, const UIColor& color)
        {
            m_Element->DrawBackground = true;
            m_Element->InlineStyle.BorderThickness = thickness;
            m_Element->InlineStyle.BorderColor = color;
            m_Element->InlineStyle.BorderToken.clear();
            return *this;
        }
        UIWidget& Border(float thickness, std::string_view token)
        {
            m_Element->DrawBackground = true;
            m_Element->InlineStyle.BorderThickness = thickness;
            m_Element->InlineStyle.BorderToken = std::string(token);
            m_Element->InlineStyle.BorderColor.reset();
            return *this;
        }
        UIWidget& Radius(float all) { m_Element->InlineStyle.CornerRadius = UICornerRadius::All(all); return *this; }
        UIWidget& Radius(const UICornerRadius& r) { m_Element->InlineStyle.CornerRadius = r; return *this; }
        UIWidget& TextColor(const UIColor& color)
        {
            m_Element->InlineStyle.TextColor = color;
            m_Element->InlineStyle.TextToken.clear();
            return *this;
        }
        UIWidget& TextColor(std::string_view token)
        {
            m_Element->InlineStyle.TextToken = std::string(token);
            m_Element->InlineStyle.TextColor.reset();
            return *this;
        }
        UIWidget& FontSize(float size) { m_Element->InlineStyle.FontSize = size; return *this; }
        // A registered font ("Medium", "SemiBold", "Bold", ...) for this element's text.
        UIWidget& Font(std::string_view name) { m_Element->FontName = std::string(name); return *this; }
        UIWidget& Shadow(float blur, const UIColor& color = { 0.0f, 0.0f, 0.0f, 0.35f }, UIVec2 offset = { 0.0f, 4.0f })
        {
            m_Element->DrawBackground = true;
            m_Element->InlineStyle.ShadowBlur = blur;
            m_Element->InlineStyle.ShadowColor = color;
            m_Element->InlineStyle.ShadowOffset = offset;
            return *this;
        }

        UIWidget& Primary() { m_Element->StyleVariant = "primary"; return *this; }
        UIWidget& Background(bool draw = true) { m_Element->DrawBackground = draw; return *this; }
        UIWidget& Tooltip(std::string tip) { m_Element->Tooltip = std::move(tip); return *this; }
        UIWidget& Visible(bool visible) { m_Element->Visible = visible; return *this; }
        UIWidget& Visibility(UIVisibility vis) { m_Element->Visibility = vis; return *this; }
        UIWidget& Hidden() { m_Element->Visibility = UIVisibility::Hidden; return *this; }
        UIWidget& Collapsed() { m_Element->Visibility = UIVisibility::Collapsed; return *this; }
        UIWidget& Opacity(float alpha) { m_Element->Opacity = alpha; return *this; }
        UIWidget& Translate(float x, float y) { m_Element->RenderTransform.Translate = { x, y }; return *this; }
        UIWidget& Scale(float s) { m_Element->RenderTransform.Scale = { s, s }; return *this; }
        UIWidget& Scale(float sx, float sy) { m_Element->RenderTransform.Scale = { sx, sy }; return *this; }
        UIWidget& Enabled(bool enabled) { m_Element->SetEnabled(enabled); return *this; }
        UIWidget& Name(std::string name) { m_Element->Name = std::move(name); return *this; }

        UIWidget& RefOut(Ref<T>& out) { out = m_Element; return *this; }

    private:
        Ref<T> m_Element;
    };

    namespace Detail
    {
        inline void AppendChildren(UIElement& parent, std::initializer_list<Ref<UIElement>> children)
        {
            for (const auto& child : children)
            {
                if (child)
                    parent.AddChild(child);
            }
        }
    }

    inline UIWidget<UIStackBox> VStack(float spacing, std::initializer_list<Ref<UIElement>> children = {})
    {
        auto box = MakeUI<UIStackBox>(UIOrientation::Vertical, spacing);
        Detail::AppendChildren(*box, children);
        return UIWidget<UIStackBox>(std::move(box));
    }

    inline UIWidget<UIStackBox> VStack(std::initializer_list<Ref<UIElement>> children)
    {
        return VStack(6.0f, children);
    }

    inline UIWidget<UIStackBox> HStack(float spacing, std::initializer_list<Ref<UIElement>> children = {})
    {
        auto box = MakeUI<UIStackBox>(UIOrientation::Horizontal, spacing);
        Detail::AppendChildren(*box, children);
        return UIWidget<UIStackBox>(std::move(box));
    }

    inline UIWidget<UIStackBox> HStack(std::initializer_list<Ref<UIElement>> children)
    {
        return HStack(6.0f, children);
    }

    inline UIWidget<UIWrapBox> Wrap(float hSpacing, float vSpacing, std::initializer_list<Ref<UIElement>> children = {})
    {
        auto box = MakeUI<UIWrapBox>(hSpacing, vSpacing);
        Detail::AppendChildren(*box, children);
        return UIWidget<UIWrapBox>(std::move(box));
    }

    inline UIWidget<UIWrapBox> Wrap(std::initializer_list<Ref<UIElement>> children)
    {
        return Wrap(6.0f, 6.0f, children);
    }

    inline UIWidget<UIGridBox> Grid(uint32_t columns, float colSpacing, float rowSpacing,
                                    std::initializer_list<Ref<UIElement>> children = {})
    {
        auto box = MakeUI<UIGridBox>(columns, colSpacing, rowSpacing);
        Detail::AppendChildren(*box, children);
        return UIWidget<UIGridBox>(std::move(box));
    }

    inline UIWidget<UIGridBox> Grid(uint32_t columns, std::initializer_list<Ref<UIElement>> children)
    {
        return Grid(columns, 6.0f, 6.0f, children);
    }

    inline UIWidget<UIGrid> GridLayout(
        std::initializer_list<UIGridLength> columns,
        std::initializer_list<UIGridLength> rows = {},
        std::initializer_list<Ref<UIElement>> children = {},
        float gap = 6.0f)
    {
        auto grid = MakeUI<UIGrid>(std::vector<UIGridLength>(columns), std::vector<UIGridLength>(rows), gap, gap);
        Detail::AppendChildren(*grid, children);
        return UIWidget<UIGrid>(std::move(grid));
    }

    inline UIWidget<UIGrid> AutoGrid(
        std::initializer_list<UIGridLength> columns,
        std::initializer_list<Ref<UIElement>> children = {},
        float gap = 6.0f)
    {
        auto grid = MakeUI<UIGrid>(std::vector<UIGridLength>(columns), std::vector<UIGridLength>{}, gap, gap);
        grid->AutoFlow = true;
        Detail::AppendChildren(*grid, children);
        return UIWidget<UIGrid>(std::move(grid));
    }

    inline UIWidget<UIDockPanel> DockPanel(
        std::initializer_list<Ref<UIElement>> children = {},
        bool lastChildFill = true,
        float spacing = 0.0f)
    {
        auto dock = MakeUI<UIDockPanel>(lastChildFill, spacing);
        Detail::AppendChildren(*dock, children);
        return UIWidget<UIDockPanel>(std::move(dock));
    }

    inline UIWidget<UICanvas> Canvas(std::initializer_list<Ref<UIElement>> children = {})
    {
        auto canvas = MakeUI<UICanvas>();
        Detail::AppendChildren(*canvas, children);
        return UIWidget<UICanvas>(std::move(canvas));
    }

    inline UIWidget<UIOverlayBox> Overlay(std::initializer_list<Ref<UIElement>> children = {})
    {
        auto overlay = MakeUI<UIOverlayBox>();
        Detail::AppendChildren(*overlay, children);
        return UIWidget<UIOverlayBox>(std::move(overlay));
    }

    inline UIWidget<UISpacer> Spacer(float flexWeight = 1.0f)
    {
        return UIWidget<UISpacer>(MakeUI<UISpacer>(flexWeight));
    }

    inline UIWidget<UIScrollView> Scroll(std::initializer_list<Ref<UIElement>> children = {}, float spacing = 8.0f)
    {
        auto scroll = MakeUI<UIScrollView>();
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        scroll->ChildSpacing = spacing;
        Detail::AppendChildren(*scroll, children);
        return UIWidget<UIScrollView>(std::move(scroll));
    }

    inline UIWidget<UIGroupBox> Card(std::string title, std::initializer_list<Ref<UIElement>> children = {})
    {
        auto card = MakeUI<UIGroupBox>(std::move(title));
        for (const auto& child : children)
        {
            if (child)
                card->AddContent(child);
        }
        return UIWidget<UIGroupBox>(std::move(card));
    }

    inline UIWidget<UIMenuBar> MenuBar(
        std::initializer_list<std::pair<std::string, std::vector<UIMenuItem>>> menus)
    {
        auto bar = MakeUI<UIMenuBar>();
        for (const auto& [title, items] : menus)
            bar->AddMenu(title, items);
        return UIWidget<UIMenuBar>(std::move(bar));
    }

    inline UIWidget<UILabel> Label(std::string text = {}, float fontSize = 0.0f)
    {
        return UIWidget<UILabel>(MakeUI<UILabel>(std::move(text), fontSize));
    }

    inline UIWidget<UIButton> Button(std::string text = {}, std::function<void()> onClick = {})
    {
        return UIWidget<UIButton>(MakeUI<UIButton>(std::move(text), std::move(onClick)));
    }

    inline UIWidget<UICheckBox> CheckBox(std::string label = {}, bool checked = false,
                                         std::function<void(bool)> onChanged = {})
    {
        return UIWidget<UICheckBox>(MakeUI<UICheckBox>(std::move(label), checked, std::move(onChanged)));
    }

    inline UIWidget<UISlider> Slider(float value = 0.0f, float min = 0.0f, float max = 1.0f,
                                     std::function<void(float)> onChanged = {})
    {
        return UIWidget<UISlider>(MakeUI<UISlider>(value, min, max, std::move(onChanged)));
    }

    inline UIWidget<UITextInput> TextInput(std::string text = {}, std::string placeholder = {})
    {
        return UIWidget<UITextInput>(MakeUI<UITextInput>(std::move(text), std::move(placeholder)));
    }

    inline UIWidget<UISeparator> Separator(UIOrientation orientation = UIOrientation::Horizontal, float thickness = 1.0f)
    {
        return UIWidget<UISeparator>(MakeUI<UISeparator>(orientation, thickness));
    }
}

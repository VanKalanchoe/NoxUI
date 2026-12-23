#include "NoxUI/Widgets/UIPropertyRows.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Core/UITheme.h"
#include "NoxUI/Layout/UILayout.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UIIcons.h"
#include "NoxUI/Rendering/UISvgIcons.h"
#include "NoxUI/Widgets/UIButton.h"
#include "NoxUI/Widgets/UICheckBox.h"
#include "NoxUI/Widgets/UIColorPicker.h"
#include "NoxUI/Widgets/UIDragScalar.h"
#include "NoxUI/Widgets/UIDropdown.h"
#include "NoxUI/Widgets/UIIcon.h"
#include "NoxUI/Widgets/UIIconButton.h"
#include "NoxUI/Widgets/UILabel.h"
#include "NoxUI/Widgets/UISeparator.h"
#include "NoxUI/Widgets/UISlider.h"
#include "NoxUI/Widgets/UIToggleSwitch.h"
#include "NoxUI/Widgets/UITextInput.h"

namespace NoxUI
{
    namespace
    {
        constexpr const char* kReasonClass = "PropertyReason";

        UIColor Token(UIContext* context, const char* name, const UIColor& fallback)
        {
            if (!context)
                context = UIContext::GetCurrent();
            return context && context->GetTheme() ? context->GetTheme()->GetToken(name, fallback) : fallback;
        }

        // A Text / Note colour: the caller's, or (alpha below 0) the theme's muted text.
        UIColor MutedOr(UIContext* context, const glm::vec4& color)
        {
            if (color.a < 0.0f)
                return Token(context, "TextMuted", { 0.60f, 0.62f, 0.68f, 1.0f });
            return UIColor{ color.r, color.g, color.b, color.a };
        }

        Ref<UILabel> ColoredLabel(const std::string& text, float size, const UIColor& color)
        {
            Ref<UILabel> label(new UILabel(text, size));
            label->FontSizeOverride = size;
            label->UseColorOverride = true;
            label->ColorOverride = color;
            return label;
        }

        // The value side of a row: the editor, then (hidden until EnableWhen needs it) why it is greyed out.
        // maxWidth: the widest the editor gets (a wide panel does not stretch a number field or a drop-down across it).
        Ref<UIStackBox> ValueBox(UIContext* context, const Ref<UIElement>& editor, bool fillEditor, float maxWidth = 0.0f)
        {
            Ref<UIStackBox> box(new UIStackBox(UIOrientation::Horizontal, 6.0f));
            box->StyleClass = "PropertyValue"; // (its gap from the theme when it has one)
            box->WidthMode = UISizeMode::Fill;
            box->VAlign = UIAlignment::Center;
            if (editor)
            {
                if (fillEditor)
                {
                    editor->WidthMode = UISizeMode::Fill;
                    editor->FlexWeight = 1.0f;
                    if (maxWidth > 0.0f)
                        editor->MaxSize.x = std::min(editor->MaxSize.x, maxWidth);
                }
                box->AddChild(editor);
            }
            Ref<UILabel> reason = ColoredLabel("", 14.0f, Token(context, "PropertyReason", Token(context, "Warning", { 0.85f, 0.62f, 0.22f, 1.0f })));
            reason->StyleClass = kReasonClass;
            reason->VAlign = UIAlignment::Center;
            reason->Visible = false;
            box->AddChild(reason);
            return box;
        }

        UILabel* ReasonLabelOf(UIElement* element)
        {
            if (!element)
                return nullptr;
            if (auto* label = dynamic_cast<UILabel*>(element); label && label->StyleClass == kReasonClass)
                return label;
            for (const auto& child : element->GetChildren())
                if (UILabel* found = ReasonLabelOf(child.get()))
                    return found;
            return nullptr;
        }

        // A card's header: a chevron and the title; a click opens or closes the card.
        // A card's title: the chevron, the component's icon when it has one, the title (a long one ends in "..."). Theme class CardHeader:
        // its padding (the chevron starts at its left), gap (between chevron, icon and title), font and colour; metrics
        // chevron_size (8) and icon_size (16).
        class UICardHeader final : public UIElement
        {
        public:
            void HashState(UIStateHasher& h) const override
            {
                UIElement::HashState(h);
                h(m_Title, m_Icon, m_Expanded);
            }
            const std::type_info& StateHashClass() const override { return typeid(UICardHeader); }
            UICardHeader(std::string title, std::string icon, bool expanded)
                : m_Title(std::move(title)), m_Icon(std::move(icon)), m_Expanded(expanded)
            {
                StyleClass = "CardHeader";
                DrawBackground = false;
                HitTestMode = UIHitTestMode::Self;
                WidthMode = UISizeMode::Fill;
                FlexWeight = 1.0f;
                HeightMode = UISizeMode::Auto;
            }

            std::function<void()> OnToggle;
            void SetExpanded(bool expanded) { m_Expanded = expanded; }

            bool OnPointerUp(const UIPointerEvent& e) override
            {
                if (e.Button == UIMouseButton::Left && IsEnabled() && GetBounds().Contains(e.Position))
                {
                    auto onToggle = OnToggle;
                    if (onToggle)
                        onToggle();
                    return true;
                }
                return false;
            }

        protected:
            float FontSize() const { const float size = GetResolvedStyle().FontSize; return size > 0.0f ? size : 16.5f; }
            float Gap() const { const float gap = GetResolvedStyle().Gap; return gap >= 0.0f ? gap : 9.0f; }
            float IconSize() const { return m_Icon.empty() ? 0.0f : GetResolvedStyle().Metric("icon_size", 16.0f); }
            float TitleLeft() const
            {
                const UIStyleBox& style = GetResolvedStyle();
                const float icon = IconSize();
                return style.Padding.Left + style.Metric("chevron_size", 8.0f) + Gap() + (icon > 0.0f ? icon + Gap() : 0.0f);
            }

            UIVec2 ComputeDesiredSize() override
            {
                const UIStyleBox& style = GetResolvedStyle();
                const UIVec2 ts = UILabel::MeasureText(m_Title, GetFont(), FontSize());
                return { TitleLeft() + ts.x + style.Padding.Right, std::max(24.0f, ts.y + style.Padding.Vertical()) };
            }

            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                const UIStyleBox& style = GetResolvedStyle();
                const float cy = (b.Min.y + b.Max.y) * 0.5f;
                const bool hovered = HasState(GetState(), UIState::Hovered);
                const UIColor textColor = style.TextColor;
                const UIColor chevronColor = hovered ? theme.GetToken("Accent", textColor) : theme.GetToken("TextMuted", textColor);
                const float chevron = style.Metric("chevron_size", 8.0f);
                Icons::DrawChevron(drawList, { b.Min.x + style.Padding.Left + chevron * 0.5f, cy }, chevron, m_Expanded, chevronColor, 1.7f);
                if (const float icon = IconSize(); icon > 0.0f)
                {
                    const float x = b.Min.x + style.Padding.Left + chevron + Gap();
                    UISvgIcons::Get().Draw(drawList, m_Icon, { x, cy - icon * 0.5f }, { x + icon, cy + icon * 0.5f }, textColor);
                }

                // The title never leaves the header: a long one ends in "...".
                const float fontSize = FontSize();
                const float left = b.Min.x + TitleLeft();
                const std::string shown = UILabel::ElideText(m_Title, GetFont(), fontSize, b.Max.x - style.Padding.Right - left);
                const UIVec2 ts = UILabel::MeasureText(shown, GetFont(), fontSize);
                drawList.AddText(shown, GetFont(), { left, cy - ts.y * 0.5f }, fontSize, textColor);
            }

        private:
            Ref<UIFont> GetFont() const { const std::string& name = GetFontName(); return name.empty() ? nullptr : UIFont::GetFont(name); }

            std::string m_Title;
            std::string m_Icon;
            bool m_Expanded = true;
        };
    }

    UIPropertyRow::UIPropertyRow(const Ref<UIElement>& label, const Ref<UIElement>& value)
        : m_Label(label), m_LabelArea(label), m_Value(value)
    {
        StyleClass = "PropertyRow";
        WidthMode = UISizeMode::Fill;
        AddChild(label);
        AddChild(value);
    }

    void UIPropertyRow::SetLeadingAction(const Ref<UIElement>& action)
    {
        RemoveChild(m_LabelArea);
        if (m_LabelArea != m_Label)
        {
            m_LabelArea->RemoveChild(m_Label);
            m_LabelArea = m_Label;
        }
        if (action)
        {
            auto line = Ref<UIStackBox>(new UIStackBox(UIOrientation::Horizontal, 0.f));
            line->WidthMode = UISizeMode::Fill;
            line->AddChild(action);
            m_Label->WidthMode = UISizeMode::Fill;
            line->AddChild(m_Label);
            m_LabelArea = line;
        }
        AddChild(m_LabelArea);
    }

    void UIPropertyRow::SetLabelMenu(std::function<std::vector<UIMenuItem>()> items)
    {
        if (!m_Label) return;
        auto* label = m_Label.get();
        label->HitTestMode = UIHitTestMode::Self;
        label->OnMouseDown = [](const UIPointerEvent& e) { return e.Button == 1 || e.Button == 3; };
        label->OnMouseUp = [label, items = std::move(items)](const UIPointerEvent& e)
        {
            if ((e.Button != 1 && e.Button != 3) || !label->GetBounds().Contains(e.Position)) return false;
            if (auto* context = UIContext::GetCurrent())
                UIMenuPopup::ShowPopupMenu(*context, label->GetBounds(), items());
            return true;
        };
    }

    void UIPropertyRow::ApplyStyleLayout(const UIStyleBox& style)
    {
        LabelRatio = style.Metric("label_ratio", LabelRatio);
        MinLabelWidth = style.Metric("label_min", MinLabelWidth);
        MaxLabelWidth = style.Metric("label_max", MaxLabelWidth);
        StackBelowWidth = style.Metric("stack_below", StackBelowWidth);
        StackGap = style.Metric("stack_gap", StackGap);
        StackWhenCramped = style.Metric("stack_cramped", StackWhenCramped ? 1.0f : 0.0f) != 0.0f;
        if (style.Gap >= 0.0f)
            Gap = style.Gap;
        PadY = style.Metric("pad_y", PadY);
        Padding.Top = Padding.Bottom = PadY;
        // (the parents' styles are applied before their children's: their padding is this frame's)
        float indent = 0.0f;
        for (const UIElement* parent = GetParent(); parent; parent = parent->GetParent())
            if (parent->StyleClass == "PropertyGroup")
                indent += parent->Padding.Left;
        LabelIndent = indent;
    }

    float UIPropertyRow::LabelWidth(float width) const
    {
        // The label column is measured from the outermost row's edge (the indents included), so every row's editor starts at
        // the same x: an indented row's indent comes out of its label (the Details panel way), whatever label_min says.
        const float full = std::clamp((width + LabelIndent) * LabelRatio, MinLabelWidth, MaxLabelWidth);
        return std::max(0.0f, full - LabelIndent);
    }

    bool UIPropertyRow::IsStacked(float width) const
    {
        if (StackBelowWidth > 0.0f && width < StackBelowWidth)
            return true;
        if (!StackWhenCramped || !m_Value)
            return false;
        // (an editor that loses content beside the label: X / Y / Z number fields in a narrow Inspector; UIElement::MinimumWidth)
        m_Value->Measure();
        return m_Value->MinimumWidth() > width - LabelWidth(width) - Gap + 0.5f;
    }

    float UIPropertyRow::ComputeHeightForWidth(float width)
    {
        if (IsStacked(width))
            return m_LabelArea->HeightForWidth(width) + StackGap + m_Value->HeightForWidth(width) + Padding.Vertical();
        const float labelW = LabelWidth(width);
        const float valueW = std::max(0.0f, width - labelW - Gap);
        return std::max(m_LabelArea->HeightForWidth(labelW), m_Value->HeightForWidth(valueW)) + Padding.Vertical();
    }

    UIVec2 UIPropertyRow::ComputeDesiredSize()
    {
        const UIVec2 l = m_LabelArea->Measure();
        const UIVec2 v = m_Value->Measure();
        return { std::min(l.x, std::max(0.0f, MaxLabelWidth - LabelIndent)) + Gap + v.x, std::max(l.y, v.y) + Padding.Vertical() };
    }

    void UIPropertyRow::ArrangeChildren(const UIRect& rect)
    {
        if (IsStacked(rect.Width()))
        {
            // Narrow: the label on its own line, the editor under it at the row's full width.
            const float labelH = m_LabelArea->HeightForWidth(rect.Width());
            const float valueY = rect.Min.y + labelH + StackGap;
            m_LabelArea->Arrange({ rect.Min, { rect.Max.x, rect.Min.y + labelH } });
            m_Value->Arrange({ { rect.Min.x, valueY }, { rect.Max.x, std::max(valueY, std::min(rect.Max.y, valueY + m_Value->HeightForWidth(rect.Width()))) } });
            return;
        }
        const float labelW = LabelWidth(rect.Width());
        const float valueX = rect.Min.x + labelW + Gap;
        const float valueH = std::min(rect.Height(), m_Value->HeightForWidth(std::max(0.0f, rect.Max.x - valueX)));
        const float valueY = rect.Min.y + (rect.Height() - valueH) * 0.5f;
        const float labelH = std::min(rect.Height(), m_LabelArea->HeightForWidth(labelW)); // (a long label wraps)
        const float labelY = rect.Min.y + (rect.Height() - labelH) * 0.5f;
        m_LabelArea->Arrange({ { rect.Min.x, labelY }, { rect.Min.x + labelW, labelY + labelH } });
        m_Value->Arrange({ { valueX, valueY }, { rect.Max.x, valueY + valueH } });
    }

    UICollapsibleCard UICollapsibleCard::Create(const std::string& title, bool expanded, std::function<void(bool)> onExpandChanged,
                                                std::function<std::vector<UIMenuItem>()> menuItems, const std::string& menuTooltip,
                                                const std::string& icon)
    {
        // The sizes are the theme's: Card (its fill, corners), CardHeaderRow (the title row's padding, gap, height), CardHeader (the
        // title), CardBody (the rows' padding and gap), .CardMore (the "..." button's size).
        Ref<UIStackBox> card(new UIStackBox(UIOrientation::Vertical, 0.0f));
        card->WidthMode = UISizeMode::Fill;
        card->StyleClass = "Card";
        card->DrawBackground = true;
        card->Padding = UIThickness::All(0.0f);

        Ref<UIStackBox> headerRow(new UIStackBox(UIOrientation::Horizontal, 0.0f));
        headerRow->WidthMode = UISizeMode::Fill;
        headerRow->StyleClass = "CardHeaderRow";
        headerRow->PaddingFromStyle = true;
        headerRow->DrawBackground = true;
        headerRow->VAlign = UIAlignment::Center;

        Ref<UIStackBox> body(new UIStackBox(UIOrientation::Vertical, 0.0f));
        body->WidthMode = UISizeMode::Fill;
        body->StyleClass = "CardBody";
        body->PaddingFromStyle = true;
        body->Visible = expanded;

        Ref<UICardHeader> header(new UICardHeader(title, icon, expanded));
        header->VAlign = UIAlignment::Center;
        UICardHeader* headerRaw = header.get();
        UIStackBox* bodyRaw = body.get();
        header->OnToggle = [headerRaw, bodyRaw, onExpandChanged]()
        {
            const bool next = !bodyRaw->Visible;
            bodyRaw->Visible = next;
            headerRaw->SetExpanded(next);
            if (onExpandChanged)
                onExpandChanged(next);
        };
        headerRow->AddChild(header);

        if (menuItems)
        {
            Ref<UIIconButton> more(new UIIconButton([](UIDrawList& drawList, const UIRect& b, const UIColor& color)
            {
                Icons::DrawMoreDots(drawList, b.Center(), 12.0f, color, false);
            }, menuTooltip));
            more->WidthMode = UISizeMode::Auto;
            more->HeightMode = UISizeMode::Auto;
            more->StyleClasses = { "CardMore" };
            more->OnClickAt = [menuItems](const UIRect& b)
            {
                UIContext* context = UIContext::GetCurrent();
                std::vector<UIMenuItem> items = menuItems();
                if (context && !items.empty())
                    UIMenuPopup::ShowPopupMenu(*context, b, std::move(items), true);
            };
            headerRow->AddChild(more);
        }

        card->AddChild(headerRow);
        card->AddChild(body);
        return { card, body };
    }

    UIPropertyRows::UIPropertyRows(Ref<UIStackBox> body, UIContext* context, Ref<UIElement> card)
        : m_Body(std::move(body)), m_Card(std::move(card)), m_Context(context)
    {
    }

    Ref<UIDragScalar> UIPropertyRows::SliderField(float value, float min, float max, std::function<void(float)> onChanged)
    {
        Ref<UIDragScalar> field(new UIDragScalar(value, 0.01f, std::move(onChanged)));
        field->WidthMode = UISizeMode::Fill;
        field->Min = min;
        field->Max = max;
        field->ShowFill = true;
        field->Format = (max - min) > 20.0f ? "{:.1f}" : "{:.3f}";
        field->Tooltip = "Drag to change, click to type a value";
        return field;
    }

    Ref<UIElement> UIPropertyRows::Row(const std::string& labelText, const Ref<UIElement>& editor, const std::string& tooltip)
    {
        Ref<UILabel> label = ColoredLabel(labelText, 16.0f, Token(m_Context, "PropertyLabel", Token(m_Context, "Text", { 0.93f, 0.93f, 0.95f, 1.0f })));
        label->VAlign = UIAlignment::Center;
        // A name too long for its column wraps onto a second line (never "..."); the tooltip says what the setting does.
        label->WordWrap = true;
        if (!tooltip.empty())
            label->Tooltip = tooltip;

        Ref<UIStackBox> value(new UIStackBox(UIOrientation::Horizontal, 4.0f));
        value->WidthMode = UISizeMode::Fill;
        value->VAlign = UIAlignment::Center;
        if (editor)
        {
            // Any editor that fills the row stops at EditorWidth (a vector's fields, an asset picker): wide panels leave the rest empty.
            if (editor->WidthMode == UISizeMode::Fill && m_Style.EditorWidth > 0.0f)
                editor->MaxSize.x = std::min(editor->MaxSize.x, m_Style.EditorWidth);
            value->AddChild(editor);
        }

        Ref<UIPropertyRow> row(new UIPropertyRow(label, value));
        row->StyleVariant = m_Style.Variant;
        row->StackBelowWidth = m_Style.StackBelowWidth;
        row->MinLabelWidth = m_Style.MinLabelWidth;
        row->MaxLabelWidth = m_Style.MaxLabelWidth;
        if (!tooltip.empty())
            row->Tooltip = tooltip;
        m_Body->AddChild(row);
        return Ref<UIElement>(row);
    }

    UIPropertyRows UIPropertyRows::Section(const std::string& title, bool openByDefault, std::unordered_map<std::string, bool>* expanded,
                                           const std::string& tooltip)
    {
        bool open = openByDefault;
        if (expanded)
            if (const auto found = expanded->find(title); found != expanded->end())
                open = found->second;
        UICollapsibleCard card = UICollapsibleCard::Create(title, open, [expanded, title](bool value)
        {
            if (expanded)
                (*expanded)[title] = value;
        });
        if (!tooltip.empty())
            card.Card->Tooltip = tooltip;
        m_Body->AddChild(card.Card);
        UIPropertyRows rows(card.Body, m_Context, card.Card);
        rows.m_Style = m_Style;
        return rows;
    }

    UIPropertyRows UIPropertyRows::Group()
    {
        Ref<UIStackBox> box(new UIStackBox(UIOrientation::Vertical, 2.0f));
        box->StyleClass = "PropertyGroup"; // (in a card: the theme can keep a setting's details with it, no divider between them)
        box->WidthMode = UISizeMode::Fill;
        box->PaddingFromStyle = true; // (the indent: the theme's PropertyGroup padding, per variant -- panels and settings pages)
        m_Body->AddChild(box);
        UIPropertyRows rows(box, m_Context);
        rows.m_Style = m_Style;
        return rows;
    }

    UIPropertyRows UIPropertyRows::Card(const std::string& title, const std::string& icon, std::function<std::string()> note,
                                        const std::string& tooltip)
    {
        Ref<UIStackBox> card(new UIStackBox(UIOrientation::Vertical, 0.0f));
        card->StyleClass = "SettingsCard";
        card->DrawBackground = true;
        card->WidthMode = UISizeMode::Fill;
        card->PaddingFromStyle = true;

        Ref<UIStackBox> head(new UIStackBox(UIOrientation::Horizontal, 10.0f));
        head->StyleClass = "SettingsCardTitle";
        head->WidthMode = UISizeMode::Fill;
        if (!tooltip.empty())
            head->Tooltip = tooltip;
        if (!icon.empty())
        {
            Ref<UIIcon> glyph(new UIIcon(icon, 17.0f));
            glyph->InlineStyle.TextToken = "TextMuted";
            glyph->VAlign = UIAlignment::Center;
            head->AddChild(glyph);
        }
        Ref<UILabel> name = ColoredLabel(title, 15.0f, Token(m_Context, "Text", { 0.93f, 0.93f, 0.95f, 1.0f }));
        name->FontName = "SemiBold";
        name->VAlign = UIAlignment::Center;
        name->WidthMode = UISizeMode::Fill;
        head->AddChild(name);
        if (note)
        {
            Ref<UILabel> count = ColoredLabel(note(), 14.0f, Token(m_Context, "TextFaint", Token(m_Context, "TextMuted", { 0.60f, 0.62f, 0.68f, 1.0f })));
            count->VAlign = UIAlignment::Center;
            head->AddChild(count);
            AppendSync(*count, [count = count.get(), note]()
            {
                std::string next = note();
                if (next != count->Text)
                    count->Text = std::move(next);
            });
        }
        head->Visible = !title.empty() || !icon.empty() || static_cast<bool>(note); // (no title: a card of rows only)
        card->AddChild(head);
        m_Body->AddChild(card);

        UIPropertyRows rows(card, m_Context, card);
        rows.m_Style = m_Style;
        return rows;
    }

    Ref<UIElement> UIPropertyRows::Row(const std::string& label, const std::vector<Ref<UIElement>>& editors, const std::string& tooltip)
    {
        Ref<UIStackBox> value = ValueBox(m_Context, nullptr, false);
        // (ValueBox's last child is the reason label: the editors go in front of it)
        Ref<UIElement> reason = value->GetChildren().empty() ? nullptr : value->GetChildren().back();
        value->ClearChildren();
        for (const Ref<UIElement>& editor : editors)
        {
            if (!editor)
                continue;
            if (editor->WidthMode == UISizeMode::Fill && editor->FlexWeight <= 0.0f)
                editor->FlexWeight = 1.0f;
            editor->VAlign = UIAlignment::Center;
            value->AddChild(editor);
        }
        if (reason)
            value->AddChild(reason);
        return Row(label, Ref<UIElement>(value), tooltip);
    }

    Ref<UIDragScalar> UIPropertyRows::IntField(std::function<int()> get, std::function<void(int)> set, int min, int max, bool applyOnRelease)
    {
        const auto apply = [set, min, max](float value)
        {
            if (set)
                set(std::clamp(static_cast<int>(std::lround(value)), min, max));
        };
        Ref<UIDragScalar> field = SliderField(static_cast<float>(get ? get() : min), static_cast<float>(min), static_cast<float>(max),
                                              applyOnRelease ? std::function<void(float)>() : std::function<void(float)>(apply));
        if (applyOnRelease)
            field->OnCommitted = apply; // (costly to apply: once, when the drag is let go or the value typed)
        field->Format = "{:.0f}";
        field->Step = 1.0f;
        AppendSync(*field, [field = field.get(), get]()
        {
            if (get && !field->IsInteracting())
                field->Value = static_cast<float>(get());
        });
        return field;
    }

    Ref<UIElement> UIPropertyRows::Check(const std::string& label, std::function<bool()> get, std::function<void(bool)> set, const std::string& tooltip)
    {
        if (m_Style.Switches)
        {
            Ref<UIToggleSwitch> toggle(new UIToggleSwitch("", get ? get() : false, [set](bool value) { if (set) set(value); }));
            toggle->SnapAnimation();
            toggle->HAlign = UIAlignment::Start;
            Ref<UIElement> row = Row(label, ValueBox(m_Context, toggle, false), tooltip);
            AppendSync(*toggle, [toggle = toggle.get(), get]()
            {
                if (get && toggle->IsChecked() != get())
                    toggle->SetChecked(get(), false);
            });
            return row;
        }
        Ref<UICheckBox> check(new UICheckBox("", get ? get() : false, [set](bool value) { if (set) set(value); }));
        Ref<UIElement> row = Row(label, ValueBox(m_Context, check, false), tooltip);
        AppendSync(*check, [check = check.get(), get]()
        {
            if (get && !HasState(check->GetState(), UIState::Pressed))
                check->Checked = get();
        });
        return row;
    }

    Ref<UIElement> UIPropertyRows::Slider(const std::string& label, std::function<float()> get, std::function<void(float)> set, float min, float max,
                                          const char* format, const std::string& tooltip)
    {
        if (m_Style.SliderWithField)
        {
            // A track to drag and the exact value in a field at its right (drag the field or click it to type); each follows the other.
            const float start = get ? get() : min;
            Ref<UISlider> slider(new UISlider(start, min, max));
            slider->ShowValue = false;
            slider->WidthMode = UISizeMode::Fill;
            slider->FlexWeight = 1.0f;
            slider->VAlign = UIAlignment::Center;
            Ref<UIDragScalar> field(new UIDragScalar(start, (max - min) / 200.0f));
            field->Min = min;
            field->Max = max;
            field->Format = format;
            field->WidthMode = UISizeMode::Fixed;
            field->FixedSize = { 84.0f, 0.0f };
            field->Tooltip = tooltip.empty() ? std::string("Drag to change, click to type a value") : tooltip + "\n(drag, or click to type a value)";
            UISlider* sliderPtr = slider.get();
            UIDragScalar* fieldPtr = field.get();
            slider->OnChanged = [set, fieldPtr](float value) { fieldPtr->Value = value; if (set) set(value); };
            field->OnChanged = [set, sliderPtr](float value) { sliderPtr->Value = value; if (set) set(value); };
            Ref<UIStackBox> pair(new UIStackBox(UIOrientation::Horizontal, 10.0f));
            pair->VAlign = UIAlignment::Center;
            pair->AddChild(slider);
            pair->AddChild(field);
            Ref<UIElement> row = Row(label, ValueBox(m_Context, pair, true, m_Style.SliderWidth), tooltip);
            AppendSync(*field, [sliderPtr, fieldPtr, get]()
            {
                if (!get)
                    return;
                const float value = get();
                if (!sliderPtr->IsInteracting())
                    sliderPtr->Value = value;
                if (!fieldPtr->IsInteracting())
                    fieldPtr->Value = value;
            });
            return row;
        }
        Ref<UIDragScalar> field = SliderField(get ? get() : min, min, max, [set](float value) { if (set) set(value); });
        field->Format = format;
        if (!tooltip.empty())
            field->Tooltip = tooltip + "\n(drag across it, or click to type a value)";
        Ref<UIElement> row = Row(label, ValueBox(m_Context, field, true, m_Style.SliderWidth), tooltip);
        AppendSync(*field, [field = field.get(), get]()
        {
            if (get && !field->IsInteracting())
                field->Value = get();
        });
        return row;
    }

    Ref<UIElement> UIPropertyRows::Drag(const std::string& label, std::function<float()> get, std::function<void(float)> set, float speed, float min,
                                        float max, const char* format, const std::string& tooltip)
    {
        Ref<UIDragScalar> field(new UIDragScalar(get ? get() : 0.0f, speed, [set](float value) { if (set) set(value); }));
        field->Min = min;
        field->Max = max;
        field->Format = format;
        Ref<UIElement> row = Row(label, ValueBox(m_Context, field, true, m_Style.NumberWidth), tooltip);
        AppendSync(*field, [field = field.get(), get]()
        {
            if (get && !field->IsInteracting())
                field->Value = get();
        });
        return row;
    }

    Ref<UIElement> UIPropertyRows::Int(const std::string& label, std::function<int()> get, std::function<void(int)> set, int min, int max,
                                       const std::string& tooltip, bool applyOnRelease)
    {
        return Row(label, ValueBox(m_Context, IntField(std::move(get), std::move(set), min, max, applyOnRelease), true, m_Style.SliderWidth), tooltip);
    }

    Ref<UIElement> UIPropertyRows::Choice(const std::string& label, std::vector<std::string> items, std::function<int()> get, std::function<void(int)> set,
                                          const std::string& tooltip)
    {
        Ref<UIDropdown> dropdown(new UIDropdown(m_Context, std::move(items), get ? get() : 0, [set](int index) { if (set) set(index); }));
        Ref<UIElement> row = Row(label, ValueBox(m_Context, dropdown, true, m_Style.ChoiceWidth), tooltip);
        AppendSync(*dropdown, [dropdown = dropdown.get(), get]()
        {
            if (get && dropdown->GetSelectedIndex() != get())
                dropdown->SetSelectedIndex(get(), false);
        });
        return row;
    }

    Ref<UIElement> UIPropertyRows::Color3(const std::string& label, glm::vec3* target, std::function<void()> onChange, const std::string& tooltip)
    {
        Ref<UIColorEdit> color(new UIColorEdit(m_Context, UIColor(target->r, target->g, target->b, 1.0f), [target, onChange](const UIColor& c)
        {
            target->r = c.r;
            target->g = c.g;
            target->b = c.b;
            if (onChange)
                onChange();
        }));
        color->ShowAlpha = false;
        color->WidthMode = UISizeMode::Fill;
        if (m_Style.ChoiceWidth > 0.0f) // (0: no cap, the editor fills the value column)
            color->MaxSize.x = std::min(color->MaxSize.x, m_Style.ChoiceWidth);
        Ref<UIElement> row = Row(label, color, tooltip);
        AppendSync(*color, [color = color.get(), target]()
        {
            const UIColor cur = color->GetColor();
            if (std::abs(cur.r - target->r) > 1e-4f || std::abs(cur.g - target->g) > 1e-4f || std::abs(cur.b - target->b) > 1e-4f)
                color->SetColor({ target->r, target->g, target->b, 1.0f }, false);
        });
        return row;
    }

    Ref<UIElement> UIPropertyRows::Color4(const std::string& label, glm::vec4* target, std::function<void()> onChange, const std::string& tooltip)
    {
        Ref<UIColorEdit> color(new UIColorEdit(m_Context, *target, [target, onChange](const UIColor& c)
        {
            *target = c;
            if (onChange)
                onChange();
        }));
        color->WidthMode = UISizeMode::Fill;
        if (m_Style.ChoiceWidth > 0.0f) // (0: no cap, the editor fills the value column)
            color->MaxSize.x = std::min(color->MaxSize.x, m_Style.ChoiceWidth);
        Ref<UIElement> row = Row(label, color, tooltip);
        AppendSync(*color, [color = color.get(), target]()
        {
            if (glm::length(color->GetColor() - *target) > 1e-4f)
                color->SetColor(*target, false);
        });
        return row;
    }

    Ref<UIElement> UIPropertyRows::String(const std::string& label, std::string* target, const std::string& placeholder, std::function<void()> onChange,
                                          const std::string& tooltip)
    {
        Ref<UITextInput> input(new UITextInput(*target, placeholder));
        input->WidthMode = UISizeMode::Fill;
        if (m_Style.TextWidth > 0.0f) // (0: no cap, the field fills the value column)
            input->MaxSize.x = std::min(input->MaxSize.x, m_Style.TextWidth);
        input->OnChanged = [target, onChange](const std::string& v)
        {
            *target = v;
            if (onChange)
                onChange();
        };
        Ref<UIElement> row = Row(label, input, tooltip);
        AppendSync(*input, [input = input.get(), target]()
        {
            if (!HasState(input->GetState(), UIState::Focused) && input->Text != *target)
                input->Text = *target;
        });
        return row;
    }

    Ref<UIElement> UIPropertyRows::Text(std::function<std::string()> text, const glm::vec4& color)
    {
        Ref<UILabel> label = ColoredLabel(text ? text() : std::string(), 15.0f, MutedOr(m_Context, color));
        label->WordWrap = true;
        label->WidthMode = UISizeMode::Fill;
        label->StyleClass = "PropertyNote";
        label->PaddingFromStyle = true;
        // An empty status line takes no room (collapsed, not hidden: ShowWhen keeps Visible for itself, and a card draws no
        // divider for it).
        label->Visibility = label->Text.empty() ? UIVisibility::Collapsed : UIVisibility::Visible;
        m_Body->AddChild(label);
        AppendSync(*label, [label = label.get(), text]()
        {
            if (text)
            {
                std::string next = text();
                if (next != label->Text)
                    label->Text = std::move(next);
            }
            const UIVisibility visibility = label->Text.empty() ? UIVisibility::Collapsed : UIVisibility::Visible;
            if (label->Visibility != visibility)
                label->Visibility = visibility;
        });
        return label;
    }

    Ref<UIElement> UIPropertyRows::Note(const std::string& text, const glm::vec4& color)
    {
        Ref<UILabel> label = ColoredLabel(text, 15.0f, MutedOr(m_Context, color));
        label->WordWrap = true;
        label->WidthMode = UISizeMode::Fill;
        label->StyleClass = "PropertyNote";
        label->PaddingFromStyle = true;
        m_Body->AddChild(label);
        return label;
    }

    Ref<UIElement> UIPropertyRows::Button(const std::string& label, std::function<void()> onClick, const std::string& tooltip)
    {
        Ref<UIButton> button(new UIButton(label, std::move(onClick)));
        button->HAlign = UIAlignment::Start;
        if (!tooltip.empty())
            button->Tooltip = tooltip;
        m_Body->AddChild(button);
        return button;
    }

    Ref<UIElement> UIPropertyRows::Header(const std::string& title, const std::string& tooltip)
    {
        Ref<UILabel> label = ColoredLabel(title, 17.0f, Token(m_Context, "PropertySubheader", Token(m_Context, "Text", { 0.93f, 0.93f, 0.95f, 1.0f })));
        label->Margin = UIThickness{ 0.0f, 6.0f, 0.0f, 2.0f };
        if (!tooltip.empty())
            label->Tooltip = tooltip;
        m_Body->AddChild(label);
        return label;
    }

    Ref<UIElement> UIPropertyRows::Separator()
    {
        Ref<UISeparator> separator(new UISeparator());
        separator->Margin = UIThickness::Symmetric(0.0f, 3.0f);
        m_Body->AddChild(separator);
        return separator;
    }

    void UIPropertyRows::ShowWhen(const Ref<UIElement>& element, Cond when)
    {
        AppendSync(*element, [element = element.get(), when]()
        {
            const bool show = !when || when();
            if (element->Visible != show)
                element->Visible = show;
        });
    }

    void UIPropertyRows::EnableWhen(const Ref<UIElement>& element, Cond when, std::function<std::string()> reason)
    {
        // (Only with a reason: a container's first row has its own reason label, which this must not hide every frame.)
        UILabel* reasonLabel = reason ? ReasonLabelOf(element.get()) : nullptr;
        element->VeilWhenDisabled = true;
        AppendSync(*element, [element = element.get(), when, reason, reasonLabel]()
        {
            const bool enabled = !when || when();
            if (element->IsEnabled() != enabled)
                element->SetEnabled(enabled);
            if (reasonLabel)
            {
                const std::string text = !enabled && reason ? reason() : std::string();
                reasonLabel->Visible = !text.empty();
                if (reasonLabel->Text != text)
                    reasonLabel->Text = text;
            }
        });
    }

    void UIPropertyRow::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(LabelRatio, MinLabelWidth, MaxLabelWidth, StackBelowWidth, StackWhenCramped, LabelIndent, Gap, StackGap, PadY, m_Label, m_Value);
    }
}

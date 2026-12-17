#include "NoxUI/Widgets/UIChoiceList.h"

#include <algorithm>

#include "NoxUI/Core/UITheme.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UISvgIcons.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    namespace
    {
        Ref<UILabel> TextLine(const std::string& text, float size, const char* token, const char* font = nullptr)
        {
            Ref<UILabel> label(new UILabel(text, size));
            label->FontSizeOverride = size;
            label->InlineStyle.TextToken = token;
            if (font)
                label->FontName = font;
            label->HitTestMode = UIHitTestMode::None;
            label->Elide = UITextElide::End;
            return label;
        }

        // One option: a click on it (released inside) picks it. Its parts take no pointer of their own, so the whole option is
        // under the mouse (its hover look) wherever the pointer is on it.
        class ChoiceItem : public UIStackBox
        {
        public:
            ChoiceItem(UIOrientation orientation, std::function<void()> onPick)
                : UIStackBox(orientation, 0.0f), m_OnPick(std::move(onPick))
            {
                DrawBackground = true;
                PaddingFromStyle = true;
                HitTestMode = UIHitTestMode::Self;
                Interactive = true;
            }

            bool OnPointerUp(const UIPointerEvent& e) override
            {
                if (e.Button == 1 && IsEnabled() && GetBounds().Contains(e.Position))
                {
                    if (m_OnPick)
                        m_OnPick();
                    return true;
                }
                return UIStackBox::OnPointerUp(e);
            }

        private:
            std::function<void()> m_OnPick;
        };

        // A radio at a list row's right: a ring (token Radio), or for the picked row a thick ring in Accent (the row's fill in its
        // middle). Its size: theme class ChoiceRadio (width, height), else 20.
        class RadioMark : public UIElement
        {
        public:
            NOXUI_STATE_HASH(RadioMark)
            bool Picked = false;

        protected:
            UIVec2 ComputeDesiredSize() override { return { 20.0f, 20.0f }; }
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                const float size = std::min(b.Width(), b.Height());
                const UIVec2 c = b.Center();
                const UIVec2 min{ c.x - size * 0.5f, c.y - size * 0.5f };
                const UIVec2 max{ min.x + size, min.y + size };
                const float ring = Picked ? size * 0.3f : std::max(1.5f, size * 0.1f);
                const UIColor color = Picked ? theme.GetToken("Accent", { 0.93f, 0.93f, 0.95f, 1.0f })
                                             : theme.GetToken("Radio", { 0.23f, 0.24f, 0.28f, 1.0f });
                drawList.AddRoundedRect(min, max, UIColor{ 0.0f, 0.0f, 0.0f, 0.0f }, glm::vec4(size * 0.5f), ring, color);
            }
        };

        // A list row's picture: a tile (theme class ChoiceThumb: width, height, fill, corners) with the icon in its middle, faint.
        class ThumbTile : public UIElement
        {
        public:
            NOXUI_STATE_HASH(ThumbTile)
            std::string Icon;

            ThumbTile()
            {
                StyleClass = "ChoiceThumb";
                DrawBackground = true;
                HitTestMode = UIHitTestMode::None;
            }

        protected:
            UIVec2 ComputeDesiredSize() override { return { 56.0f, 38.0f }; }
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                UIElement::OnPaint(drawList, theme);
                const UIRect& b = GetBounds();
                const float size = std::min(18.0f, std::min(b.Width(), b.Height()));
                const UIVec2 c = b.Center();
                UISvgIcons::Get().Draw(drawList, Icon, { c.x - size * 0.5f, c.y - size * 0.5f }, { c.x + size * 0.5f, c.y + size * 0.5f },
                                       theme.GetToken("TextFaint", { 0.43f, 0.45f, 0.51f, 1.0f }));
            }
        };

        // A picture card's well: its fill from the style, the picture drawn by the application inside it.
        class PictureWell : public UIElement
        {
        public:
            NOXUI_STATE_HASH(PictureWell)
            UIPictureChoice::Painter Paint;
            bool Picked = false;

            PictureWell()
            {
                StyleClass = "ChoicePicture";
                DrawBackground = true;
                WidthMode = UISizeMode::Fill;
                HitTestMode = UIHitTestMode::None;
            }

        protected:
            UIVec2 ComputeDesiredSize() override { return { 0.0f, 84.0f }; }
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                UIElement::OnPaint(drawList, theme);
                if (Paint)
                    Paint(drawList, GetBounds(), theme, Picked);
            }
        };
    }

    void RadioMark::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Picked);
    }

    void ThumbTile::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Icon);
    }

    void PictureWell::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Picked);
    }

    // ---- UIOptionList ----

    UIOptionList::UIOptionList(std::vector<Option> options, int selectedIndex, std::function<void(int)> onSelectionChanged)
        : UIStackBox(UIOrientation::Vertical, 4.0f)
        , OnSelectionChanged(std::move(onSelectionChanged))
        , m_Options(std::move(options))
        , m_SelectedIndex(selectedIndex)
    {
        StyleClass = "ChoiceList";
        WidthMode = UISizeMode::Fill;
        Rebuild();
    }

    void UIOptionList::SetOptions(std::vector<Option> options)
    {
        m_Options = std::move(options);
        if (m_SelectedIndex >= static_cast<int>(m_Options.size()))
            m_SelectedIndex = -1;
        Rebuild();
    }

    void UIOptionList::SetSelectedIndex(int index, bool notify)
    {
        const int next = index < 0 || index >= static_cast<int>(m_Options.size()) ? -1 : index;
        if (next == m_SelectedIndex)
            return;
        m_SelectedIndex = next;
        const auto& rows = GetChildren();
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        {
            rows[i]->StyleVariant = i == m_SelectedIndex ? "on" : "";
            // (the radio is the row's last child)
            if (!rows[i]->GetChildren().empty())
                if (auto* radio = dynamic_cast<RadioMark*>(rows[i]->GetChildren().back().get()))
                    radio->Picked = i == m_SelectedIndex;
        }
        if (notify && OnSelectionChanged && m_SelectedIndex >= 0)
            OnSelectionChanged(m_SelectedIndex);
    }

    void UIOptionList::Rebuild()
    {
        ClearChildren();
        for (int i = 0; i < static_cast<int>(m_Options.size()); ++i)
        {
            const Option& option = m_Options[i];
            Ref<ChoiceItem> row(new ChoiceItem(UIOrientation::Horizontal, [this, i]() { SetSelectedIndex(i, true); }));
            row->StyleClass = "ChoiceRow";
            row->StyleVariant = i == m_SelectedIndex ? "on" : "";
            row->WidthMode = UISizeMode::Fill;
            row->Spacing = 16.0f;
            row->Tooltip = option.Tooltip;

            if (!option.Icon.empty())
            {
                Ref<ThumbTile> thumb(new ThumbTile());
                thumb->Icon = option.Icon;
                thumb->VAlign = UIAlignment::Center;
                row->AddChild(thumb);
            }

            Ref<UIStackBox> text(new UIStackBox(UIOrientation::Vertical, 3.0f));
            text->WidthMode = UISizeMode::Fill;
            text->VAlign = UIAlignment::Center;
            text->HitTestMode = UIHitTestMode::None;
            text->AddChild(TextLine(option.Title, 15.5f, "Text", "SemiBold"));
            if (!option.Detail.empty())
                text->AddChild(TextLine(option.Detail, 13.0f, "TextFaint"));
            row->AddChild(text);

            Ref<RadioMark> radio(new RadioMark());
            radio->StyleClass = "ChoiceRadio";
            radio->Picked = i == m_SelectedIndex;
            radio->VAlign = UIAlignment::Center;
            radio->HitTestMode = UIHitTestMode::None;
            row->AddChild(radio);
            AddChild(row);
        }
    }

    void UIOptionList::HashState(UIStateHasher& h) const
    {
        UIStackBox::HashState(h);
        h(m_SelectedIndex, m_Options.size());
    }

    // ---- UIPictureChoice ----

    UIPictureChoice::UIPictureChoice(std::vector<Option> options, int selectedIndex, std::function<void(int)> onSelectionChanged)
        : UIStackBox(UIOrientation::Horizontal, 12.0f)
        , OnSelectionChanged(std::move(onSelectionChanged))
        , m_Options(std::move(options))
        , m_SelectedIndex(selectedIndex)
    {
        StyleClass = "PictureChoice";
        WidthMode = UISizeMode::Fill;
        Rebuild();
    }

    void UIPictureChoice::SetOptions(std::vector<Option> options)
    {
        m_Options = std::move(options);
        if (m_SelectedIndex >= static_cast<int>(m_Options.size()))
            m_SelectedIndex = -1;
        Rebuild();
    }

    void UIPictureChoice::SetSelectedIndex(int index, bool notify)
    {
        const int next = index < 0 || index >= static_cast<int>(m_Options.size()) ? -1 : index;
        if (next == m_SelectedIndex)
            return;
        m_SelectedIndex = next;
        const auto& cards = GetChildren();
        for (int i = 0; i < static_cast<int>(cards.size()); ++i)
        {
            const bool picked = i == m_SelectedIndex;
            cards[i]->StyleVariant = picked ? "on" : "";
            const auto& parts = cards[i]->GetChildren();
            if (!parts.empty())
                if (auto* well = dynamic_cast<PictureWell*>(parts.front().get()))
                    well->Picked = picked;
            if (parts.size() > 2)
                parts[2]->InlineStyle.TextToken = picked ? "TextMuted" : "TextFaint";
        }
        if (notify && OnSelectionChanged && m_SelectedIndex >= 0)
            OnSelectionChanged(m_SelectedIndex);
    }

    void UIPictureChoice::Rebuild()
    {
        ClearChildren();
        for (int i = 0; i < static_cast<int>(m_Options.size()); ++i)
        {
            const Option& option = m_Options[i];
            const bool picked = i == m_SelectedIndex;
            Ref<ChoiceItem> card(new ChoiceItem(UIOrientation::Vertical, [this, i]() { SetSelectedIndex(i, true); }));
            card->StyleClass = "ChoiceCard";
            card->StyleVariant = picked ? "on" : "";
            card->WidthMode = UISizeMode::Fill;
            card->FlexWeight = 1.0f;
            card->Spacing = 4.0f;
            card->Tooltip = option.Tooltip;

            Ref<PictureWell> well(new PictureWell());
            well->Paint = option.Paint;
            well->Picked = picked;
            well->Margin = UIThickness{ 0.0f, 0.0f, 0.0f, 8.0f };
            card->AddChild(well);
            Ref<UILabel> title = TextLine(option.Title, 15.0f, "Text", "SemiBold");
            title->HAlign = UIAlignment::Center;
            card->AddChild(title);
            Ref<UILabel> detail = TextLine(option.Detail, 13.0f, picked ? "TextMuted" : "TextFaint");
            detail->HAlign = UIAlignment::Center;
            detail->Visible = !option.Detail.empty();
            card->AddChild(detail);
            AddChild(card);
        }
    }

    void UIPictureChoice::HashState(UIStateHasher& h) const
    {
        UIStackBox::HashState(h);
        h(m_SelectedIndex, m_Options.size());
    }
}

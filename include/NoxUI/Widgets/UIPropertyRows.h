#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Widgets/UIMenu.h"

namespace NoxUI
{
    class UIContext;
    class UIDragScalar;
    class UIStackBox;

    // A label and its editor side by side: the label column a third of the width (76 to 170 px, concept F's 170), the editor the rest,
    // both centred on the row's height (an editor taller than one line -- a vector, a wrapped text -- makes the row taller). Narrower
    // than StackBelowWidth, the label goes on its own line above the editor. A label too long for its column wraps.
    //
    // Theme class PropertyRow (variant: UIPropertyRows::Style::Variant), its metrics replace the fields below when set:
    // label_ratio, label_min, label_max (the label column), stack_below, stack_gap, pad_y (above and below the content),
    // stack_cramped (1: the label also goes above the editor when the editor's least width does not fit beside it -- a vector's
    // X / Y / Z fields in a narrow panel); `gap` the space between label and editor; min_height the row's least height.
    class UIPropertyRow : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIPropertyRow)
        UIPropertyRow(const Ref<UIElement>& label, const Ref<UIElement>& value);

        float Gap = 8.0f;      // between the label column and the editor
        float StackGap = 4.0f; // between the label and the editor when stacked
        float LabelRatio = 0.34f;
        float MinLabelWidth = 76.0f, MaxLabelWidth = 170.0f;
        float StackBelowWidth = 0.0f; // 0: always side by side
        bool StackWhenCramped = false; // the label above the editor when the editor's MinimumWidth does not fit beside it
        float PadY = 0.0f;            // above and below the row's content (theme metric pad_y): a tall editor never touches a divider
        // How far this row sits in from the rows above it: the left padding of the PropertyGroup boxes around it (UIPropertyRows::
        // Group; the theme's PropertyGroup padding), read with the style. The label column gets that much narrower, so the editors
        // of indented rows start at the same x as their parent's (like Unreal's Details panel).
        float LabelIndent = 0.0f;
        const Ref<UIElement>& LabelWidget() const { return m_Label; }
        const Ref<UIElement>& ValueWidget() const { return m_Value; }
        void SetLeadingAction(const Ref<UIElement>& action);
        void SetLabelMenu(std::function<std::vector<UIMenuItem>()> items);
        float LabelWidth(float width) const;
        bool IsStacked(float width) const;
        float ComputeHeightForWidth(float width) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& rect) override;
        void ApplyStyleLayout(const UIStyleBox& style) override;

    private:
        Ref<UIElement> m_Label, m_LabelArea;
        Ref<UIElement> m_Value;
    };

    // A card with a header that opens and closes its body: a chevron, an icon (`icon`: a UISvgIcons name such as "lucide:box"; empty:
    // none) and the title (a long one ends in "..."), and at the right a "..." button when there is a menu (MenuItems, read when it is
    // opened). Theme classes: Card (fill, corners), CardHeaderRow (the title row: padding, gap, height), CardHeader (the title: its
    // padding, gap, font; metrics chevron_size, icon_size), CardBody (the rows' padding and gap), .CardMore (the "..." button's size).
    struct UICollapsibleCard
    {
        Ref<UIStackBox> Card;
        Ref<UIStackBox> Body;

        static UICollapsibleCard Create(const std::string& title, bool expanded, std::function<void(bool expanded)> onExpandChanged = {},
                                        std::function<std::vector<UIMenuItem>()> menuItems = {}, const std::string& menuTooltip = "Options",
                                        const std::string& icon = {});
    };

    // Rows of live settings in a panel: each row reads its value through a getter every frame and writes through a setter, so a value
    // changed elsewhere (a preset, a console command, a script) shows at once -- the panel is built once, not every frame. A row can
    // be shown only while a condition holds (ShowWhen) and greyed out with the reason next to it while another does not (EnableWhen).
    // Each row follows its value through the UI's per-element sync (UIElement::OnSync): nothing to run by hand, nothing left running
    // after the rows are gone. Rows go into `body` (a vertical UIStackBox); Section and Group return builders for nested bodies.
    //
    // Theme tokens: PropertyLabel (row labels; else Text), PropertySubheader (Header; else Text), PropertyReason (why a row is greyed out;
    // else Warning), TextMuted (Text / Note without a colour). Sizes: labels 16 px, notes 15, headers 17, reasons 14.
    class UIPropertyRows
    {
    public:
        using Cond = std::function<bool()>;

        // How the rows look. Settings pages (UISettingsView) use switches and a slider with its value in a field beside it, panels
        // like the Inspector the compact check boxes and fill-bar fields. Section and Group builders take their parent's style.
        struct Style
        {
            // The rows' theme variant (PropertyRow.<Variant>: their label column, gaps and height; "page" on settings pages).
            std::string Variant;
            bool Switches = false;        // Check: a UIToggleSwitch instead of a check box
            bool SliderWithField = false; // Slider: a track to drag and a number field at its right
            // The widest an editor gets; 0 (the default): every editor fills the value column, so all of a card's fields end on one
            // line (the style guide's grid). An application that wants narrower controls in a wide panel sets them.
            float NumberWidth = 0.0f;     // Drag (a number)
            float SliderWidth = 0.0f;     // Slider (a track and its field, or a fill-bar field), Int
            float ChoiceWidth = 0.0f;     // Choice (a drop-down), Color3 / Color4
            float TextWidth = 0.0f;       // String
            float EditorWidth = 0.0f;     // any other editor that fills its row (Row(label, editor))
            float StackBelowWidth = 0.0f; // rows narrower than this put the label above the editor (0: never)
            // The label column: a third of the row, between these (UIPropertyRow::MinLabelWidth / MaxLabelWidth). Indented rows give
            // their indent back from it, so a settings page with deep groups wants the wider column.
            float MinLabelWidth = 76.0f;
            float MaxLabelWidth = 170.0f;
        };

        UIPropertyRows(Ref<UIStackBox> body, UIContext* context, Ref<UIElement> card = nullptr);

        // A collapsible card (its open state kept in `expanded` by title, so a rebuild keeps it); its rows go into the returned builder.
        UIPropertyRows Section(const std::string& title, bool openByDefault, std::unordered_map<std::string, bool>* expanded,
                               const std::string& tooltip = {});
        // Rows indented under the last one (a setting's details), in a box of their own the conditions can show or hide at once
        // (theme class PropertyGroup: its padding the indent, its gap the space between the rows, metrics divider_before 0 keeps a
        // card's divider from drawing between a setting and them).
        UIPropertyRows Group();
        // A group of settings on a page: a card (theme class SettingsCard: its fill, padding, a divider between rows) with a title
        // row (SettingsCardTitle: its height and gap) -- an icon ("<set>:<icon>", muted), the title, and at the right `note` (a
        // count such as "3 scenes", read every frame; faint); no title, icon or note: a card of rows only. Its rows go into the
        // returned builder. The settings window's search
        // filters a card's rows like a page's and hides a card with none left (a match in the title keeps all of them).
        UIPropertyRows Card(const std::string& title, const std::string& icon = {}, std::function<std::string()> note = {},
                            const std::string& tooltip = {});

        // A label and any editor as one row (UIPropertyRow); the label's tooltip is the whole label and `tooltip`.
        Ref<UIElement> Row(const std::string& label, const Ref<UIElement>& editor, const std::string& tooltip = {});
        // A label and several editors side by side in the value column (a width and a height); editors that fill share the room.
        // The value column is theme class PropertyValue (its `gap` the space between the editors).
        Ref<UIElement> Row(const std::string& label, const std::vector<Ref<UIElement>>& editors, const std::string& tooltip = {});

        Ref<UIElement> Check(const std::string& label, std::function<bool()> get, std::function<void(bool)> set, const std::string& tooltip = {});
        // A field with a fill bar between min and max (drag across it or click to type).
        Ref<UIElement> Slider(const std::string& label, std::function<float()> get, std::function<void(float)> set, float min, float max,
                              const char* format = "{:.2f}", const std::string& tooltip = {});
        Ref<UIElement> Drag(const std::string& label, std::function<float()> get, std::function<void(float)> set, float speed,
                            float min = 0.0f, float max = 0.0f, const char* format = "{:.2f}", const std::string& tooltip = {});
        // applyOnRelease: `set` runs once when a drag is let go or a value typed, not on every step (something costly to apply).
        Ref<UIElement> Int(const std::string& label, std::function<int()> get, std::function<void(int)> set, int min, int max,
                           const std::string& tooltip = {}, bool applyOnRelease = false);
        Ref<UIElement> Choice(const std::string& label, std::vector<std::string> items, std::function<int()> get, std::function<void(int)> set,
                              const std::string& tooltip = {});
        // A colour or a text over a value whose address stays put (settings, a component edited in place).
        Ref<UIElement> Color3(const std::string& label, glm::vec3* target, std::function<void()> onChange = {}, const std::string& tooltip = {});
        Ref<UIElement> Color4(const std::string& label, glm::vec4* target, std::function<void()> onChange = {}, const std::string& tooltip = {});
        Ref<UIElement> String(const std::string& label, std::string* target, const std::string& placeholder = {}, std::function<void()> onChange = {},
                              const std::string& tooltip = {});
        // Text that follows a value (stats); `color` the text's (alpha below 0: the theme's TextMuted).
        Ref<UIElement> Text(std::function<std::string()> text, const glm::vec4& color = glm::vec4(-1.0f));
        Ref<UIElement> Note(const std::string& text, const glm::vec4& color = glm::vec4(-1.0f));
        Ref<UIElement> Button(const std::string& label, std::function<void()> onClick, const std::string& tooltip = {});
        Ref<UIElement> Header(const std::string& title, const std::string& tooltip = {});
        Ref<UIElement> Separator();

        // The element is shown only while `when` holds.
        void ShowWhen(const Ref<UIElement>& element, Cond when);
        // The element is greyed out while `when` does not hold; `reason` (when given) says why, after the row's editor.
        void EnableWhen(const Ref<UIElement>& element, Cond when, std::function<std::string()> reason = {});

        // A 0..1 (or min..max) value as one field: its fill bar is the slider (drag across it), a click types the exact value.
        static Ref<UIDragScalar> SliderField(float value, float min, float max, std::function<void(float)> onChanged);
        // The field Int() puts in its row, on its own (for a Row with several editors): it follows `get` while not dragged or typed in.
        static Ref<UIDragScalar> IntField(std::function<int()> get, std::function<void(int)> set, int min, int max, bool applyOnRelease = false);
        // The first element of type T in a row (or any element), depth first: the field String() made, to give it a Suffix.
        template <class T>
        static T* Find(UIElement* root)
        {
            if (!root)
                return nullptr;
            if (T* found = dynamic_cast<T*>(root))
                return found;
            for (const Ref<UIElement>& child : root->GetChildren())
                if (T* found = Find<T>(child.get()))
                    return found;
            return nullptr;
        }

        const Ref<UIStackBox>& GetBody() const { return m_Body; }
        // The outer collapsible card for a Section() (use this with ShowWhen, not GetBody(), so the header and chevron stay in sync).
        Ref<UIElement> GetCard() const { return m_Card ? m_Card : Ref<UIElement>(m_Body); }
        UIContext* GetContext() const { return m_Context; }
        void SetStyle(const Style& style) { m_Style = style; }
        const Style& GetStyle() const { return m_Style; }

    private:
        Ref<UIStackBox> m_Body;
        Ref<UIElement> m_Card;
        UIContext* m_Context = nullptr;
        Style m_Style;
    };
}

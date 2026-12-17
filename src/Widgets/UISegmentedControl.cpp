#include "NoxUI/Widgets/UISegmentedControl.h"

#include <algorithm>

#include "NoxUI/Widgets/UIButton.h"

namespace NoxUI
{
    UISegmentedControl::UISegmentedControl(
        std::vector<std::string> segments,
        int selectedIndex,
        std::function<void(int)> onSelectionChanged)
        : UIStackBox(UIOrientation::Horizontal, 3.0f)
        , OnSelectionChanged(std::move(onSelectionChanged))
        , m_Segments(std::move(segments))
        , m_SelectedIndex(selectedIndex)
    {
        StyleClass = "TextInput";
        DrawBackground = true;
        ClipChildren = true;
        WidthMode = UISizeMode::Fill;
        Padding = UIThickness::All(3.0f);
        Rebuild();
    }

    void UISegmentedControl::SetSegments(std::vector<std::string> segments)
    {
        m_Segments = std::move(segments);
        m_SelectedIndex = m_Segments.empty() || m_SelectedIndex < 0
            ? -1
            : std::clamp(m_SelectedIndex, 0, static_cast<int>(m_Segments.size()) - 1);
        Rebuild();
    }

    void UISegmentedControl::SetSelectedIndex(int index, bool notify)
    {
        if (m_Segments.empty())
            return;
        // Below 0: none picked (a value none of the segments stands for, such as a resolution that is no preset).
        const int clamped = index < 0 ? -1 : std::clamp(index, 0, static_cast<int>(m_Segments.size()) - 1);
        if (m_SelectedIndex == clamped)
            return;
        m_SelectedIndex = clamped;

        const auto& children = GetChildren();
        for (int i = 0; i < static_cast<int>(children.size()); ++i)
            children[i]->StyleVariant = (i == m_SelectedIndex) ? "on" : "segment"; // (see Rebuild)

        if (notify && OnSelectionChanged && m_SelectedIndex >= 0)
            OnSelectionChanged(m_SelectedIndex);
    }

    void UISegmentedControl::Rebuild()
    {
        ClearChildren();
        for (int i = 0; i < static_cast<int>(m_Segments.size()); ++i)
        {
            Ref<UIButton> btn(new UIButton(m_Segments[i], [this, i]()
            {
                SetSelectedIndex(i, true);
            }));
            btn->AutoIcon = false; // a choice
            btn->StyleClass = "Button";
            // The picked segment is "Button.on"; the others "Button.segment" (a theme without that style draws them as buttons).
            btn->StyleVariant = (i == m_SelectedIndex) ? "on" : "segment";
            btn->WidthMode = UISizeMode::Fill;
            btn->HeightMode = UISizeMode::Fill; // (as high as the control's well inside its padding, whatever a button's height is)
            AddChild(btn);
        }
    }

    void UISegmentedControl::HashState(UIStateHasher& h) const
    {
        UIStackBox::HashState(h);
        h(m_Segments, m_SelectedIndex);
    }
}

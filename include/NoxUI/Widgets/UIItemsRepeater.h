#pragma once

#include <cstdint>
#include <string>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Layout/UILayout.h"

namespace NoxUI
{
    // Data-driven list/grid repeater widget (WPF/Noesis ItemsControl / ItemsRepeater style).
    // Instantiates ItemTemplateXml once per data row bound from UIDataContext::SetItems(ItemsSource, rows).
    class UIItemsRepeater : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIItemsRepeater)
        UIItemsRepeater();

        std::string ItemsSource;
        std::string ItemTemplateXml;
        UIOrientation Orientation = UIOrientation::Vertical;
        float Spacing = 6.0f;
        int Columns = 1;
        bool Selectable = false;
        int SelectedIndex = -1;
        std::string SelectedPrefix = "Selected"; // copies clicked row fields into "{SelectedPrefix}.{Field}" in UIDataContext
        std::string SelectionCommand;            // optional command invoked when an item is selected

        uint64_t GetLastAppliedHash() const { return m_LastAppliedHash; }
        void SetLastAppliedHash(uint64_t hash) { m_LastAppliedHash = hash; }
        void InvalidateItems() { m_LastAppliedHash = 0; }

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;

    private:
        uint64_t m_LastAppliedHash = 0;
    };
}

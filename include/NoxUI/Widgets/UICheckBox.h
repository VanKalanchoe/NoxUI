#pragma once

#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    class UICheckBox : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UICheckBox)
        explicit UICheckBox(std::string label = {}, bool checked = false, std::function<void(bool)> onChanged = {});

        std::string Label;
        bool Checked = false;
        UIColor AccentColor{ 0.259f, 0.529f, 0.961f, 1.0f };
        bool UseCustomAccent = false;
        std::function<void(bool)> OnChanged;

        bool OnPointerUp(const UIPointerEvent& e) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;
    };
}

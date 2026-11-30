#pragma once

#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    class UILabel;

    // Animated pill-shaped toggle switch with optional label.
    class UIToggleSwitch : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIToggleSwitch)
        explicit UIToggleSwitch(
            std::string label = {},
            bool checked = false,
            std::function<void(bool)> onToggled = {});

        void SetChecked(bool checked, bool notify = false);
        bool IsChecked() const { return m_Checked; }
        void SnapAnimation() { m_AnimT = m_Checked ? 1.0f : 0.0f; }

        void SetLabel(const std::string& label);
        std::string GetLabel() const;

        UIColor OnColor{ 0.24f, 0.56f, 0.96f, 1.0f };
        bool UseCustomOnColor = false;
        UIColor OffColor{ 0.14f, 0.15f, 0.18f, 1.0f };
        bool UseCustomOffColor = false;
        UIColor KnobColor{ 0.96f, 0.97f, 1.0f, 1.0f };
        bool UseCustomKnobColor = false;
        float TrackRadius = -1.0f; // < 0: classic pill; >= 0: custom sharp/chamfered radius for track & knob
        bool ShowStateText = false; // renders crisp ON / OFF indicator inside custom track
        std::function<void(bool)> OnToggled;

        bool OnPointerUp(const UIPointerEvent& e) override;

    protected:
        void OnUpdate(float dt) override;
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        bool m_Checked = false;
        float m_AnimT = 0.0f;
        Ref<UILabel> m_Label;
    };
}

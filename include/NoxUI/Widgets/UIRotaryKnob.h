#pragma once

#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // Circular rotary dial knob (vertical drag to adjust value, displays active arc & readout).
    class UIRotaryKnob : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIRotaryKnob)
        explicit UIRotaryKnob(
            std::string label = {},
            float value = 0.5f,
            float minValue = 0.0f,
            float maxValue = 1.0f,
            std::function<void(float)> onChanged = {});

        void SetValue(float value, bool notify = false);
        float GetValue() const { return m_Value; }

        std::string Label;
        float MinValue = 0.0f;
        float MaxValue = 1.0f;
        std::function<void(float)> OnChanged;
        // The readout under the knob (default "%.2f"): e.g. "-4.0 dB", "L 20".
        std::function<std::string(float)> FormatValue;
        // The dial's radius in pixels (0: from the font size, as before). Small knobs fit a mixer strip or a track header.
        float Radius = 0.0f;
        // Ctrl+click puts the value back to DefaultValue (Unreal's and most DAWs' reset), when ResetOnCtrlClick is on.
        float DefaultValue = 0.0f;
        bool ResetOnCtrlClick = false;
        // Value change per pixel dragged up = (MaxValue - MinValue) / DragPixels; Shift drags ten times finer.
        float DragPixels = 140.0f;

        bool OnPointerDown(const UIPointerEvent& e) override;
        bool OnPointerMove(const UIPointerEvent& e) override;
        bool OnPointerUp(const UIPointerEvent& e) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        float DialRadius() const;
        std::string ValueText() const;
        float m_Value = 0.5f;
        bool m_Dragging = false;
    };
}

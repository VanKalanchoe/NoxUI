#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    class UISlider : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UISlider)
        explicit UISlider(float value = 0.0f, float min = 0.0f, float max = 1.0f,
                          std::function<void(float)> onChanged = {});

        float Value = 0.0f;
        float Min = 0.0f;
        float Max = 1.0f;
        float Step = 0.0f;
        bool ShowValue = true;
        std::string Format = "{:.2f}";
        UIColor AccentColor{ 0.259f, 0.529f, 0.961f, 1.0f };
        bool UseCustomAccent = false;
        UIColor TrackColor{ 0.12f, 0.13f, 0.16f, 1.0f };
        bool UseCustomTrack = false;
        UIColor ThumbColor{ 0.96f, 0.97f, 1.0f, 1.0f };
        bool UseCustomThumb = false;
        float TrackHeight = 0.0f;    // <= 0: default auto track height
        UIVec2 ThumbSize{ 0.0f, 0.0f }; // <= 0: default round thumb; e.g. (6, 18) for sharp tactical blade thumb
        float ThumbRadius = -1.0f;   // < 0: round; >= 0: custom thumb corner radius
        std::function<void(float)> OnChanged;
        // While it is dragged or a value is typed into it (a value read elsewhere should not overwrite it then).
        bool IsInteracting() const { return m_Dragging || m_Editing; }

        bool OnPointerDown(const UIPointerEvent& e) override;
        bool OnPointerMove(const UIPointerEvent& e) override;
        bool OnPointerUp(const UIPointerEvent& e) override;
        bool OnKeyDown(const UIKeyEvent& e) override;
        bool OnTextInput(std::string_view text) override;
        void OnUpdate(float deltaTime) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        void UpdateFromPointerX(float x);
        void BeginEdit();
        void CommitEdit(bool apply);

        bool m_Dragging = false;
        bool m_Editing = false;
        bool m_SelectAll = false;
        std::string m_EditText;
        size_t m_Cursor = 0;
        float m_BlinkTimer = 0.0f;
        uint64_t m_LastClickTicks = 0;
    };
}

#pragma once

#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    class UITextInput : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UITextInput)
        explicit UITextInput(std::string text = {}, std::string placeholder = {});

        std::string Text;
        std::string Placeholder;
        bool ReadOnly = false;
        // Faint text at the field's right end, inside it (a unit, "width", or what a value becomes: "Windows 1.0.0.0"); the text
        // scrolls before it. SuffixBoxed draws it in a small outlined box.
        std::string Suffix;
        bool SuffixBoxed = false;

        std::function<void(const std::string&)> OnChanged;
        std::function<void(const std::string&)> OnSubmit;

        bool OnPointerDown(const UIPointerEvent& e) override;
        bool OnPointerMove(const UIPointerEvent& e) override;
        bool OnPointerUp(const UIPointerEvent& e) override;
        bool OnKeyDown(const UIKeyEvent& e) override;
        bool OnTextInput(std::string_view text) override;

        void SelectAll();
        bool HasSelection() const { return m_SelectionAnchor != m_Cursor; }
        std::string GetSelectedText() const;

    protected:
        void OnUpdate(float dt) override;
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        float SuffixWidth(const UIStyleBox& style) const; // (the room the suffix takes at the right, with its gap; 0 without one)
        size_t HitTestCursor(float screenX) const;
        void DeleteSelection();
        void EnsureCaretVisible();

        size_t m_Cursor = 0;
        size_t m_SelectionAnchor = 0;
        bool m_DraggingSelection = false;
        bool m_WasFocusedOnPress = false;
        float m_ScrollX = 0.0f;
        float m_BlinkTimer = 0.0f;
        uint64_t m_LastClickTicks = 0;
    };
}

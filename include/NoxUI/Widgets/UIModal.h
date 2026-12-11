#pragma once

#include <functional>

#include "NoxUI/Core/UIRef.h"
#include "NoxUI/Core/UIElement.h"
#include <string>
#include <vector>

namespace NoxUI
{
    class UIContext;

    // Convenience helpers for centered modal confirmation and text-prompt overlays.
    class UIModal
    {
    public:
        static void ShowConfirm(
            UIContext& context,
            std::string title,
            std::string message,
            std::function<void()> onConfirm,
            std::function<void()> onCancel = {},
            std::string confirmLabel = "Confirm",
            std::string cancelLabel = "Cancel",
            bool destructive = false); // an "Are you sure?" that deletes: the confirm button in the "danger" class (red)

        static void ShowPrompt(
            UIContext& context,
            std::string title,
            std::string message,
            std::string defaultValue,
            std::string placeholder,
            std::function<void(const std::string&)> onSubmit,
            std::function<void()> onCancel = {});

        // A dialog with your own content between its title and its buttons (an import's options). Buttons close the dialog
        // and then call their action; Escape and a press beside the dialog act as the last button (Cancel).
        struct Button
        {
            std::string Label;
            std::function<void()> OnClick;
            bool Primary = false;
            // Clickable only while this holds (checked every frame): a Replace that waits until something is picked.
            std::function<bool()> Enabled;
            // Deletes or discards something: drawn in the "danger" class (red) -- the confirm button of an "Are you sure?".
            bool Danger = false;
        };
        static void ShowCustom(UIContext& context, std::string title, const Ref<UIElement>& content, std::vector<Button> buttons,
                               float width = 460.0f);
    };
}

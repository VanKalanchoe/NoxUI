#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace NoxUI
{
    class UIElement;

    struct UIStateSetter
    {
        std::string TargetName; // empty = self, or named descendant/root element
        std::string Property;   // any UIRegistry property ("Opacity", "Bg", "Visible", "ScaleX", etc.)
        std::string Value;
    };

    struct UIVisualState
    {
        std::string Name; // e.g. "Normal", "MouseOver", "Pressed", "Selected", "Details"
        std::vector<UIStateSetter> Setters;
        std::string StoryboardName; // optional storyboard played when entering this state
    };

    struct UIVisualStateGroup
    {
        std::string Name = "CommonStates";
        std::string ActiveState = "Normal";
        std::vector<UIVisualState> States;
    };

    enum class UITriggerEvent : uint8_t
    {
        Loaded = 0,
        Click,
        MouseEnter,
        MouseLeave,
        DataEquals
    };

    enum class UIActionKind : uint8_t
    {
        GoToState = 0,
        PlayStoryboard,
        StopStoryboard,
        SetProperty,
        InvokeCommand
    };

    struct UITriggerAction
    {
        UIActionKind Kind = UIActionKind::GoToState;
        std::string TargetName; // element name (empty = self) or storyboard/command name
        std::string Property;   // state name (GoToState), property name (SetProperty), or command param (InvokeCommand)
        std::string Value;      // value (SetProperty)
    };

    struct UITrigger
    {
        UITriggerEvent Event = UITriggerEvent::Click;
        std::string BindingKey;   // for DataEquals
        std::string CompareValue; // for DataEquals
        std::vector<UITriggerAction> Actions;
    };

    const char* TriggerEventName(UITriggerEvent ev);
    bool ParseTriggerEvent(std::string_view name, UITriggerEvent& out);

    const char* ActionKindName(UIActionKind kind);
    bool ParseActionKind(std::string_view name, UIActionKind& out);

    // Transitions a VisualStateGroup on scopeElement (or its ancestor if group is found upward) to stateName,
    // applying all UIStateSetters via UIRegistry and optionally triggering the state's StoryboardName.
    bool GoToVisualState(UIElement& scopeElement, std::string_view stateName, std::string_view groupName = {});

    // Executes declarative trigger actions relative to `self` (and its root tree).
    void ExecuteTriggerActions(UIElement& self, const std::vector<UITriggerAction>& actions);

    // Optional hooks wired by UIDocument / Studio Play Mode for PlayStoryboard / StopStoryboard / InvokeCommand actions.
    using UIStoryboardActionHandler = std::function<void(std::string_view storyboardName, bool play)>;
    using UICommandActionHandler = std::function<void(std::string_view commandName, std::string_view param)>;
    void SetGlobalStoryboardActionHandler(UIStoryboardActionHandler handler);
    void SetGlobalCommandActionHandler(UICommandActionHandler handler);
}

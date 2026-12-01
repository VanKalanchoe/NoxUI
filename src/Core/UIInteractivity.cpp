#include "NoxUI/Core/UIInteractivity.h"

#include "NoxUI/Core/UIBinding.h"
#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Core/UIReflection.h"

namespace NoxUI
{
    namespace
    {
        UIStoryboardActionHandler& GlobalStoryboardHandler()
        {
            static UIStoryboardActionHandler s_Handler;
            return s_Handler;
        }

        UICommandActionHandler& GlobalCommandHandler()
        {
            static UICommandActionHandler s_Handler;
            return s_Handler;
        }

        UIElement* FindRootElement(UIElement* el)
        {
            while (el && el->GetParent())
                el = el->GetParent();
            return el;
        }

        UIElement* ResolveTarget(UIElement& self, std::string_view targetName)
        {
            if (targetName.empty() || targetName == self.Name)
                return &self;
            if (UIElement* local = UIDataContext::FindByName(&self, targetName))
                return local;
            if (UIElement* root = FindRootElement(&self))
                return UIDataContext::FindByName(root, targetName);
            return nullptr;
        }
    }

    const char* TriggerEventName(UITriggerEvent ev)
    {
        switch (ev)
        {
        case UITriggerEvent::Loaded:     return "Loaded";
        case UITriggerEvent::Click:      return "Click";
        case UITriggerEvent::MouseEnter: return "MouseEnter";
        case UITriggerEvent::MouseLeave: return "MouseLeave";
        case UITriggerEvent::DataEquals: return "DataEquals";
        }
        return "Click";
    }

    bool ParseTriggerEvent(std::string_view name, UITriggerEvent& out)
    {
        if (name == "Loaded")     { out = UITriggerEvent::Loaded; return true; }
        if (name == "Click")      { out = UITriggerEvent::Click; return true; }
        if (name == "MouseEnter") { out = UITriggerEvent::MouseEnter; return true; }
        if (name == "MouseLeave") { out = UITriggerEvent::MouseLeave; return true; }
        if (name == "DataEquals") { out = UITriggerEvent::DataEquals; return true; }
        return false;
    }

    const char* ActionKindName(UIActionKind kind)
    {
        switch (kind)
        {
        case UIActionKind::GoToState:      return "GoToState";
        case UIActionKind::PlayStoryboard: return "PlayStoryboard";
        case UIActionKind::StopStoryboard: return "StopStoryboard";
        case UIActionKind::SetProperty:    return "SetProperty";
        case UIActionKind::InvokeCommand:  return "InvokeCommand";
        }
        return "GoToState";
    }

    bool ParseActionKind(std::string_view name, UIActionKind& out)
    {
        if (name == "GoToState")      { out = UIActionKind::GoToState; return true; }
        if (name == "PlayStoryboard") { out = UIActionKind::PlayStoryboard; return true; }
        if (name == "StopStoryboard") { out = UIActionKind::StopStoryboard; return true; }
        if (name == "SetProperty")    { out = UIActionKind::SetProperty; return true; }
        if (name == "InvokeCommand")  { out = UIActionKind::InvokeCommand; return true; }
        return false;
    }

    void SetGlobalStoryboardActionHandler(UIStoryboardActionHandler handler)
    {
        GlobalStoryboardHandler() = std::move(handler);
    }

    void SetGlobalCommandActionHandler(UICommandActionHandler handler)
    {
        GlobalCommandHandler() = std::move(handler);
    }

    bool GoToVisualState(UIElement& scopeElement, std::string_view stateName, std::string_view groupName)
    {
        const UIRegistry& reg = UIRegistry::Get();
        for (UIVisualStateGroup& group : scopeElement.VisualStateGroups)
        {
            if (!groupName.empty() && group.Name != groupName)
                continue;
            for (const UIVisualState& st : group.States)
            {
                if (st.Name != stateName)
                    continue;
                group.ActiveState = st.Name;
                for (const UIStateSetter& setter : st.Setters)
                {
                    if (UIElement* target = ResolveTarget(scopeElement, setter.TargetName))
                        reg.SetProperty(*target, setter.Property, setter.Value);
                }
                if (!st.StoryboardName.empty() && GlobalStoryboardHandler())
                    GlobalStoryboardHandler()(st.StoryboardName, true);
                return true;
            }
        }
        return false;
    }

    void ExecuteTriggerActions(UIElement& self, const std::vector<UITriggerAction>& actions)
    {
        const UIRegistry& reg = UIRegistry::Get();
        for (const UITriggerAction& act : actions)
        {
            switch (act.Kind)
            {
            case UIActionKind::GoToState:
                if (UIElement* target = ResolveTarget(self, act.TargetName))
                    GoToVisualState(*target, act.Property);
                break;
            case UIActionKind::PlayStoryboard:
                if (!act.TargetName.empty() && GlobalStoryboardHandler())
                    GlobalStoryboardHandler()(act.TargetName, true);
                break;
            case UIActionKind::StopStoryboard:
                if (!act.TargetName.empty() && GlobalStoryboardHandler())
                    GlobalStoryboardHandler()(act.TargetName, false);
                break;
            case UIActionKind::SetProperty:
                if (UIElement* target = ResolveTarget(self, act.TargetName))
                    reg.SetProperty(*target, act.Property, act.Value);
                break;
            case UIActionKind::InvokeCommand:
                if (!act.TargetName.empty() && GlobalCommandHandler())
                    GlobalCommandHandler()(act.TargetName, act.Property);
                break;
            }
        }
    }
}

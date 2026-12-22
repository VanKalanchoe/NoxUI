#include "NoxUI/Core/UIContext.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#if defined(__GNUG__)
    #include <cxxabi.h>
    #include <cstdlib>
#endif
#include <string>

#include "NoxUI/Core/UILog.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UIGlyphCache.h"
#include "NoxUI/Rendering/UIIcons.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    namespace
    {
        // A class name as written (GCC / Clang typeid names are mangled; MSVC's are readable already).
        std::string ClassName(const std::type_info& type)
        {
#if defined(__GNUG__)
            int status = 0;
            char* readable = abi::__cxa_demangle(type.name(), nullptr, nullptr, &status);
            std::string name = status == 0 && readable ? readable : type.name();
            std::free(readable);
            return name;
#else
            std::string name = type.name();
            for (const char* prefix : { "class ", "struct " })
                if (name.rfind(prefix, 0) == 0)
                    name.erase(0, std::strlen(prefix));
            return name;
#endif
        }

        struct ScopedCurrentContext
        {
            UIContext*& Slot;
            UIContext* Prev;
            ScopedCurrentContext(UIContext*& slot, UIContext* next) : Slot(slot), Prev(slot) { Slot = next; }
            ~ScopedCurrentContext() { Slot = Prev; }
        };
    }

    UIContext::UIContext()
    {
        m_Theme = UITheme::CreateDefault();
    }

    UIContext::~UIContext()
    {
        if (s_LastDrawn == this)
            s_LastDrawn = nullptr;
        if (s_Current == this)
            s_Current = nullptr;
    }

    UIColor ThemeColor(std::string_view token, const UIColor& fallback)
    {
        const UIContext* context = UIContext::s_Current ? UIContext::s_Current : UIContext::s_LastDrawn;
        return context && context->GetTheme() ? context->GetTheme()->GetToken(token, fallback) : fallback;
    }

    void UIContext::SetRoot(const Ref<UIElement>& root)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        SetFocus(nullptr);
        if (m_Hovered)
            m_Hovered->SetStateFlag(UIState::Hovered, false);
        if (m_Captured)
            m_Captured->SetStateFlag(UIState::Pressed, false);
        m_Hovered = nullptr;
        m_Captured = nullptr;
        m_CaptureButton = -1;
        m_DragPending = false;
        m_DragActive = false;
        m_ActivePayload = {};
        m_Overlays.clear();
        m_Root = root;
    }

    void UIContext::ReleaseOverlayInput(const Ref<UIElement>& old)
    {
        if (!old)
            return;
        auto inside = [&old](const Ref<UIElement>& element)
        {
            for (const UIElement* cur = element.get(); cur != nullptr; cur = cur->GetParent())
            {
                if (cur == old.get())
                    return true;
            }
            return false;
        };
        if (m_Focused && inside(m_Focused))
            SetFocus(nullptr);
        if (m_Hovered && inside(m_Hovered))
        {
            m_Hovered->SetStateFlag(UIState::Hovered, false);
            m_Hovered = nullptr;
        }
        if (m_Captured && inside(m_Captured))
        {
            m_Captured->SetStateFlag(UIState::Pressed, false);
            m_Captured = nullptr;
            m_CaptureButton = -1;
            m_DragPending = false;
        }
    }

    void UIContext::PushOverlay(const Ref<UIElement>& overlay, UIOverlayOptions options)
    {
        if (!overlay)
            return;
        m_ChangedSinceFrame = true;
        // If already in the stack, move to top with updated options.
        for (size_t i = 0; i < m_Overlays.size(); ++i)
        {
            if (m_Overlays[i].Element == overlay)
            {
                m_Overlays.erase(m_Overlays.begin() + static_cast<ptrdiff_t>(i));
                break;
            }
        }
        OverlayEntry entry{};
        entry.Element = overlay;
        entry.Options = options;
        if (options.RestoreFocus && m_Focused)
            entry.PreviousFocus = WeakRef<UIElement>(m_Focused);
        m_Overlays.push_back(std::move(entry));
    }

    void UIContext::PopOverlay()
    {
        if (m_Overlays.empty())
            return;
        m_ChangedSinceFrame = true;
        OverlayEntry top = std::move(m_Overlays.back());
        m_Overlays.pop_back();
        ReleaseOverlayInput(top.Element);
        if (top.Options.RestoreFocus)
        {
            if (Ref<UIElement> prev = top.PreviousFocus.Lock(); prev && IsInTree(prev.get()))
                SetFocus(prev.get());
        }
    }

    void UIContext::RemoveOverlay(const UIElement* overlay)
    {
        if (!overlay)
            return;
        for (size_t i = 0; i < m_Overlays.size(); ++i)
        {
            if (m_Overlays[i].Element.get() == overlay)
            {
                m_ChangedSinceFrame = true;
                OverlayEntry entry = std::move(m_Overlays[i]);
                m_Overlays.erase(m_Overlays.begin() + static_cast<ptrdiff_t>(i));
                ReleaseOverlayInput(entry.Element);
                if (entry.Options.RestoreFocus && i == m_Overlays.size())
                {
                    if (Ref<UIElement> prev = entry.PreviousFocus.Lock(); prev && IsInTree(prev.get()))
                        SetFocus(prev.get());
                }
                return;
            }
        }
    }

    void UIContext::ClearOverlays()
    {
        if (m_Overlays.empty())
            return;
        m_ChangedSinceFrame = true;
        while (!m_Overlays.empty())
            PopOverlay();
    }

    void UIContext::SetOverlay(const Ref<UIElement>& overlay)
    {
        if (!overlay)
        {
            ClearOverlays();
            return;
        }
        if (m_Overlays.size() == 1 && m_Overlays.back().Element == overlay)
            return;
        ClearOverlays();
        PushOverlay(overlay, UIOverlayOptions{});
    }

    const Ref<UIElement>& UIContext::GetOverlay() const
    {
        static const Ref<UIElement> kNullOverlay;
        return m_Overlays.empty() ? kNullOverlay : m_Overlays.back().Element;
    }

    UIElement* UIContext::HitTestLayers(const UIVec2& pos) const
    {
        for (auto it = m_Overlays.rbegin(); it != m_Overlays.rend(); ++it)
        {
            if (it->Element)
            {
                if (UIElement* hit = it->Element->HitTest(pos))
                    return hit;
            }
            if (it->Options.Modal)
                return nullptr; // Modal backdrop blocks hit-testing of layers underneath
        }
        return m_Root ? m_Root->HitTest(pos) : nullptr;
    }

    void UIContext::SetTheme(const Ref<UITheme>& theme)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        m_Theme = theme ? theme : UITheme::CreateDefault();
    }

    void UIContext::PushToast(std::string message, float durationSeconds, const UIColor& accentColor)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        if (message.empty())
            return;
        ToastItem item;
        item.Note.Title = std::move(message);
        item.Note.DurationSeconds = std::max(0.5f, durationSeconds);
        item.Remaining = item.Note.DurationSeconds;
        item.HasAccent = true;
        item.Accent = accentColor;
        m_Toasts.push_back(std::move(item));
        if (m_Toasts.size() > 5)
            m_Toasts.erase(m_Toasts.begin());
    }

    void UIContext::PushNotification(UINotification notification)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        if (notification.Title.empty() && notification.Message.empty())
            return;
        ToastItem item;
        item.Note = std::move(notification);
        item.Note.DurationSeconds = std::max(1.0f, item.Note.DurationSeconds);
        item.Remaining = item.Note.DurationSeconds;
        m_Toasts.push_back(std::move(item));
        if (m_Toasts.size() > 5)
            m_Toasts.erase(m_Toasts.begin());
    }

    bool UIContext::DismissToastAt(const UIVec2& pos)
    {
        for (auto it = m_Toasts.begin(); it != m_Toasts.end(); ++it)
        {
            if (it->Bounds.Contains(pos))
            {
                m_Toasts.erase(it);
                return true;
            }
        }
        return false;
    }

    bool UIContext::IsInTree(const UIElement* element) const
    {
        for (const UIElement* cur = element; cur != nullptr; cur = cur->GetParent())
        {
            if (cur == m_Root.get())
                return true;
            for (const OverlayEntry& ov : m_Overlays)
            {
                if (cur == ov.Element.get())
                    return true;
            }
        }
        return false;
    }

    void UIContext::DropDetachedInput()
    {
        if (m_Focused && !IsInTree(m_Focused.get()))
        {
            m_Focused->SetStateFlag(UIState::Focused, false);
            m_Focused = nullptr;
        }
        if (m_Captured && !IsInTree(m_Captured.get()))
        {
            m_Captured->SetStateFlag(UIState::Pressed, false);
            m_Captured = nullptr;
            m_DragPending = false;
        }
        if (m_Hovered && !IsInTree(m_Hovered.get()))
        {
            m_Hovered->SetStateFlag(UIState::Hovered, false);
            m_Hovered = nullptr;
        }
    }

    void UIContext::SetFocus(UIElement* element)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        Ref<UIElement> prev = m_Focused;
        if (prev.get() == element)
            return;
        if (prev)
        {
            prev->SetStateFlag(UIState::Focused, false);
            if (IsInTree(prev.get()))
                prev->OnFocusChanged(false);
        }
        if (element && element->Focusable && element->IsEnabled())
        {
            element->SetStateFlag(UIState::Focused, true);
            m_Focused = Ref<UIElement>(element);
            element->OnFocusChanged(true);
            if (m_PlatformCallbacks.StartTextInput)
                m_PlatformCallbacks.StartTextInput();
        }
        else
        {
            m_Focused = nullptr;
            if (prev && m_PlatformCallbacks.StopTextInput)
                m_PlatformCallbacks.StopTextInput();
        }
    }

    bool UIContext::MoveFocus(UIFocusDirection direction)
    {
        std::vector<UIElement*> focusables;
        auto collect = [&](auto& self, UIElement* node) -> void
        {
            if (!node || !node->IsPaintVisible() || !node->IsEnabled())
                return;
            if (node->Focusable && node->GetBounds().Width() > 0.0f && node->GetBounds().Height() > 0.0f)
                focusables.push_back(node);
            for (const auto& child : node->GetChildren())
                self(self, child.get());
        };
        UIElement* scopeRoot = m_Root.get();
        if (!m_Overlays.empty() && m_Overlays.back().Options.TrapFocus)
            scopeRoot = m_Overlays.back().Element.get();
        collect(collect, scopeRoot);
        if (focusables.empty())
            return false;

        if (!m_Focused || std::find(focusables.begin(), focusables.end(), m_Focused.get()) == focusables.end())
        {
            SetFocus(focusables.front());
            return true;
        }

        const UIVec2 origin = m_Focused->GetBounds().Center();
        UIVec2 dir{ 0.0f, 0.0f };
        switch (direction)
        {
        case UIFocusDirection::Left:  dir = { -1.0f,  0.0f }; break;
        case UIFocusDirection::Right: dir = {  1.0f,  0.0f }; break;
        case UIFocusDirection::Up:    dir = {  0.0f, -1.0f }; break;
        case UIFocusDirection::Down:  dir = {  0.0f,  1.0f }; break;
        }

        UIElement* best = nullptr;
        float bestScore = 1e30f;
        for (UIElement* cand : focusables)
        {
            if (cand == m_Focused.get())
                continue;
            const UIVec2 delta = cand->GetBounds().Center() - origin;
            const float along = glm::dot(delta, dir);
            if (along <= 1.0f)
                continue;
            const float perp = std::abs(delta.x * dir.y - delta.y * dir.x);
            // Prefer candidates closely aligned along the navigation axis.
            const float score = along + perp * 2.5f;
            if (score < bestScore)
            {
                bestScore = score;
                best = cand;
            }
        }
        if (best)
        {
            SetFocus(best);
            return true;
        }
        return false;
    }

    void UIContext::UpdateHover(const UIVec2& pos)
    {
        UIElement* nextHover = HitTestLayers(pos);
        Ref<UIElement> prevHover = m_Hovered;
        if (prevHover.get() == nextHover)
            return;

        m_HoverTime = 0.0f;

        if (prevHover)
        {
            UIPointerEvent ev{};
            ev.Position = prevHover->ScreenToLocal(pos);
            ev.Modifiers = m_Modifiers;
            prevHover->SetStateFlag(UIState::Hovered, false);
            prevHover->OnPointerLeave(ev);
        }
        if (nextHover && nextHover->IsEnabled())
        {
            UIPointerEvent ev{};
            ev.Position = nextHover->ScreenToLocal(pos);
            ev.Modifiers = m_Modifiers;
            nextHover->SetStateFlag(UIState::Hovered, true);
            nextHover->OnPointerEnter(ev);
            m_Hovered = Ref<UIElement>(nextHover);
        }
        else
        {
            m_Hovered = nullptr;
        }
    }

    void UIContext::UpdateSystemCursor(const UIVec2& pos) const
    {
        UICursorShape shape = UICursorShape::Default;
        if (!m_DragActive)
        {
            UIElement* target = m_Captured ? m_Captured.get() : m_Hovered.get();
            for (UIElement* cur = target; cur != nullptr; cur = cur->GetParent())
            {
                const UICursorShape s = cur->GetCursorShape(cur->ScreenToLocal(pos));
                if (s != UICursorShape::Default)
                {
                    shape = s;
                    break;
                }
            }
        }
        if (m_PlatformCallbacks.SetCursorShape)
            m_PlatformCallbacks.SetCursorShape(shape);
    }

    bool UIContext::DispatchPointerMove(const UIVec2& pos)
    {
        const UIVec2 delta = pos - m_LastMousePos;
        m_LastMousePos = pos;

        if (m_Captured)
        {
            if (m_DragPending && !m_DragActive)
            {
                const UIVec2 diff = pos - m_DragOrigin;
                if (diff.x * diff.x + diff.y * diff.y > 36.0f)
                {
                    for (UIElement* cur = m_Captured.get(); cur != nullptr; cur = cur->GetParent())
                    {
                        if (cur->OnDragStart)
                        {
                            if (auto payload = cur->OnDragStart())
                            {
                                m_ActivePayload = std::move(*payload);
                                m_DragActive = true;
                                break;
                            }
                        }
                    }
                    m_DragPending = false;
                }
            }
            if (m_DragActive)
            {
                UpdateSystemCursor(pos);
                return true;
            }

            UIPointerEvent ev{ m_Captured->ScreenToLocal(pos), m_Captured->ScreenDeltaToLocal(delta), {}, 0, m_Modifiers, false };
            const bool handled = m_Captured->OnPointerMove(ev);
            UpdateSystemCursor(pos);
            return handled;
        }

        UpdateHover(pos);

        bool handled = false;
        if (m_Hovered)
        {
            for (UIElement* cur = m_Hovered.get(); cur != nullptr; cur = cur->GetParent())
            {
                UIPointerEvent ev{ cur->ScreenToLocal(pos), cur->ScreenDeltaToLocal(delta), {}, 0, m_Modifiers, false };
                if (cur->OnPointerMove(ev))
                {
                    handled = true;
                    break;
                }
            }
        }
        UpdateSystemCursor(pos);
        return handled;
    }

    void UIContext::SetPointerCapture(const Ref<UIElement>& element)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        if (m_Captured && m_Captured != element)
            m_Captured->SetStateFlag(UIState::Pressed, false);
        m_Captured = element;
    }

    void UIContext::ReleasePointerCapture()
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        if (m_Captured)
            m_Captured->SetStateFlag(UIState::Pressed, false);
        m_Captured = nullptr;
        UpdateSystemCursor(m_LastMousePos);
    }

    bool UIContext::DispatchPointerDown(const UIVec2& pos, int button)
    {
        m_LastMousePos = pos;
        if (button == UIMouseButton::Left && DismissToastAt(pos))
            return true;
        while (!m_Overlays.empty())
        {
            const OverlayEntry& top = m_Overlays.back();
            if (top.Element && top.Element->HitTest(pos))
                break;
            const bool modal = top.Options.Modal;
            const bool dismiss = top.Options.DismissOnOutsideClick;
            if (dismiss)
                PopOverlay();
            if (modal)
            {
                UpdateHover(pos);
                UpdateSystemCursor(pos);
                return true; // Consume click on modal backdrop
            }
            if (!dismiss)
                break;
        }

        UpdateHover(pos);

        Ref<UIElement> hovered = m_Hovered;
        if (!hovered || !hovered->IsEnabled())
        {
            SetFocus(nullptr);
            UpdateSystemCursor(pos);
            return false;
        }

        UIElement* focusTarget = nullptr;
        for (UIElement* cur = hovered.get(); cur != nullptr; cur = cur->GetParent())
        {
            if (cur->Focusable && cur->IsEnabled())
            {
                focusTarget = cur;
                break;
            }
        }
        SetFocus(focusTarget);
        hovered->SetStateFlag(UIState::Pressed, true);
        if (!m_Captured || button == UIMouseButton::Left)
        {
            m_Captured = hovered;
            m_CaptureButton = button;
        }
        if (button == UIMouseButton::Left)
        {
            m_DragOrigin = pos;
            m_DragPending = true;
            m_DragActive = false;
        }

        for (Ref<UIElement> cur = hovered; cur != nullptr; cur = Ref<UIElement>(cur->GetParent()))
        {
            UIPointerEvent ev{ cur->ScreenToLocal(pos), {}, {}, button, m_Modifiers, false };
            if (cur->OnPointerDown(ev))
            {
                UpdateSystemCursor(pos);
                return true;
            }
        }
        UpdateSystemCursor(pos);
        return true;
    }

    bool UIContext::DispatchPointerUp(const UIVec2& pos, int button)
    {
        m_LastMousePos = pos;
        const bool matchesCapture = (m_CaptureButton < 0 || m_CaptureButton == button);
        Ref<UIElement> captured = matchesCapture ? m_Captured : nullptr;
        if (matchesCapture)
        {
            m_Captured = nullptr;
            m_CaptureButton = -1;
        }

        bool handled = false;
        if (m_DragActive && button == UIMouseButton::Left)
        {
            Ref<UIElement> target(HitTestLayers(pos));
            for (Ref<UIElement> cur = target; cur != nullptr; cur = Ref<UIElement>(cur->GetParent()))
            {
                if (cur->OnDrop && (cur->AcceptedDropType.empty() || cur->AcceptedDropType == m_ActivePayload.Type) && (!cur->CanDrop || cur->CanDrop(m_ActivePayload)))
                {
                    if (cur->OnDrop(m_ActivePayload))
                    {
                        handled = true;
                        break;
                    }
                }
            }
            m_DragActive = false;
            m_DragPending = false;
            m_ActivePayload = {};
            if (captured)
                captured->SetStateFlag(UIState::Pressed, false);
            UpdateHover(pos);
            UpdateSystemCursor(pos);
            return handled;
        }
        if (button == UIMouseButton::Left)
            m_DragPending = false;

        if (captured)
        {
            captured->SetStateFlag(UIState::Pressed, false);
            UIPointerEvent ev{ captured->ScreenToLocal(pos), {}, {}, button, m_Modifiers, false };
            handled = captured->OnPointerUp(ev);
        }

        UpdateHover(pos);
        UpdateSystemCursor(pos);
        return handled;
    }

    bool UIContext::DispatchScroll(const UIVec2& scrollDelta)
    {
        Ref<UIElement> target = m_Hovered;
        if (!target)
            return false;

        for (Ref<UIElement> cur = target; cur != nullptr; cur = Ref<UIElement>(cur->GetParent()))
        {
            UIPointerEvent ev{ cur->ScreenToLocal(m_LastMousePos), {}, scrollDelta, 0, m_Modifiers, false };
            if (cur->OnMouseWheel(ev))
                return true;
        }
        return false;
    }

    bool UIContext::DispatchKeyDown(int keyCode, uint16_t mods, bool repeat)
    {
        m_Modifiers = mods;
        s_Modifiers = mods;

        if (keyCode == static_cast<int>(UIKey::Escape) && !m_Overlays.empty())
        {
            const OverlayEntry& top = m_Overlays.back();
            if (Ref<UIElement> focused = m_Focused)
            {
                bool inOverlay = false;
                for (const UIElement* cur = focused.get(); cur != nullptr; cur = cur->GetParent())
                    inOverlay = inOverlay || cur == top.Element.get();
                UIKeyEvent ev{ keyCode, mods, repeat, false };
                if (inOverlay && focused->OnKeyDown(ev))
                    return true;
            }
            if (top.Options.DismissOnEscape)
            {
                PopOverlay();
                return true;
            }
        }

        const bool hasNonShiftMod = (mods & (UIMod::Ctrl | UIMod::Alt | UIMod::Super)) != 0;
        if (keyCode == static_cast<int>(UIKey::Tab) && !hasNonShiftMod && !(m_Focused && m_Focused->CapturesTab))
        {
            std::vector<UIElement*> focusables;
            auto collect = [&](auto& self, UIElement* node) -> void
            {
                if (!node || !node->IsPaintVisible() || !node->IsEnabled())
                    return;
                if (node->Focusable)
                    focusables.push_back(node);
                for (const auto& child : node->GetChildren())
                    self(self, child.get());
            };
            UIElement* scopeRoot = m_Root.get();
            if (!m_Overlays.empty() && m_Overlays.back().Options.TrapFocus)
                scopeRoot = m_Overlays.back().Element.get();
            collect(collect, scopeRoot);

            if (!focusables.empty())
            {
                const bool reverse = (mods & UIMod::Shift) != 0;
                int currentIdx = -1;
                for (int i = 0; i < static_cast<int>(focusables.size()); ++i)
                {
                    if (focusables[i] == m_Focused.get())
                    {
                        currentIdx = i;
                        break;
                    }
                }
                int nextIdx = 0;
                if (currentIdx >= 0)
                {
                    const int count = static_cast<int>(focusables.size());
                    nextIdx = (currentIdx + (reverse ? -1 : 1) + count) % count;
                }
                else if (reverse)
                {
                    nextIdx = static_cast<int>(focusables.size()) - 1;
                }
                SetFocus(focusables[nextIdx]);
                return true;
            }
        }

        Ref<UIElement> focused = m_Focused;
        if (!focused)
            return false;

        UIKeyEvent ev{ keyCode, mods, repeat, false };
        for (UIElement* cur = focused.get(); cur != nullptr; cur = cur->GetParent())
        {
            if (cur->OnKeyDown(ev))
                return true;
        }
        return false;
    }

    bool UIContext::DispatchTextInput(std::string_view text)
    {
        Ref<UIElement> focused = m_Focused;
        if (!focused)
            return false;

        for (UIElement* cur = focused.get(); cur != nullptr; cur = cur->GetParent())
        {
            if (cur->OnTextInput(text))
                return true;
        }
        return false;
    }

    float UIContext::ComputeEffectiveUIScale(const UIVec2& physicalViewport) const
    {
        // A reference resolution scales by the physical pixels, which already carry the display's density: the display scale
        // is not applied on top of it (a 4K screen at 200 % would otherwise scale a 1080p layout four times).
        float s = m_UIScale;
        if (m_ReferenceResolution.x > 1.0f && m_ReferenceResolution.y > 1.0f &&
            physicalViewport.x > 1.0f && physicalViewport.y > 1.0f)
        {
            const float autoS = std::min(physicalViewport.x / m_ReferenceResolution.x,
                                         physicalViewport.y / m_ReferenceResolution.y);
            if (m_WholeNumberScale)
                return std::clamp(std::floor(autoS + 0.001f), 1.0f, 16.0f);
            s *= std::clamp(autoS, 0.5f, 4.0f);
        }
        else
            s *= m_DisplayScale;
        return std::clamp(s, 0.25f, 8.0f);
    }

    bool UIContext::OnPointerMove(const UIVec2& pos)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        ScopedCurrentContext currentGuard(s_Current, this);
        DropDetachedInput();
        return DispatchPointerMove(m_EffectiveUIScale != 1.0f ? (pos / m_EffectiveUIScale) : pos);
    }

    bool UIContext::OnPointerDown(const UIVec2& pos, int button)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        ScopedCurrentContext currentGuard(s_Current, this);
        DropDetachedInput();
        if (button > 0 && button < 32)
            s_ButtonsHeld |= 1u << button;
        return DispatchPointerDown(m_EffectiveUIScale != 1.0f ? (pos / m_EffectiveUIScale) : pos, button);
    }

    bool UIContext::OnPointerUp(const UIVec2& pos, int button)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        ScopedCurrentContext currentGuard(s_Current, this);
        DropDetachedInput();
        if (button > 0 && button < 32)
            s_ButtonsHeld &= ~(1u << button);
        return DispatchPointerUp(m_EffectiveUIScale != 1.0f ? (pos / m_EffectiveUIScale) : pos, button);
    }

    bool UIContext::OnScroll(const UIVec2& scrollDelta)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        ScopedCurrentContext currentGuard(s_Current, this);
        DropDetachedInput();
        return DispatchScroll(scrollDelta);
    }

    bool UIContext::OnKeyDown(int keyCode, uint16_t mods, bool repeat)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        ScopedCurrentContext currentGuard(s_Current, this);
        DropDetachedInput();
        return DispatchKeyDown(keyCode, mods, repeat);
    }

    bool UIContext::OnTextInput(std::string_view text)
    {
        m_ChangedSinceFrame = true; // (input, or a change outside the fingerprint: the next frame is drawn)
        ScopedCurrentContext currentGuard(s_Current, this);
        DropDetachedInput();
        return DispatchTextInput(text);
    }

    void UIContext::UpdateAndRender(UIDrawList& drawList, const UIVec2& physicalViewport, float dt)
    {
        ScopedCurrentContext currentGuard(s_Current, this);
        s_LastDrawn = this;
        bool changed = m_ChangedSinceFrame;
        m_ChangedSinceFrame = false;
        if (m_Theme && m_Theme->PollHotReload())
            changed = true;

        const float nextScale = ComputeEffectiveUIScale(physicalViewport);
        if (std::abs(nextScale - m_EffectiveUIScale) > 1e-4f)
        {
            m_EffectiveUIScale = nextScale;
            changed = true;
        }
        const bool scaled = std::abs(m_EffectiveUIScale - 1.0f) > 1e-4f;
        const UIVec2 viewportSize = scaled ? (physicalViewport / m_EffectiveUIScale) : physicalViewport;
        m_ViewportSize = viewportSize;

        // What callbacks put off to this frame (they may rebuild what called them), then every element's sync.
        if (!m_Deferred.empty())
        {
            changed = true;
            std::vector<std::function<void()>> deferred = std::move(m_Deferred);
            m_Deferred.clear();
            for (std::function<void()>& action : deferred)
                if (action)
                    action();
        }
        if (!m_Root || !m_Theme)
        {
            drawList.Clear(physicalViewport);
            m_LastFrameStationary = false;
            m_LastFrameSkipped = false;
            return;
        }
        m_Root->SyncRecursive();
        for (size_t i = 0; i < m_Overlays.size(); ++i)
        {
            if (Ref<UIElement> ov = m_Overlays[i].Element)
                ov->SyncRecursive();
        }
        DropDetachedInput();
        ++UIElement::s_FrameSerial; // (what callbacks give is settled for this frame now)

        // Hover follows the pointer over what is on screen -- the last frame's layout, as pointer events see it -- before anything
        // is keyed (enter / leave handlers may change other elements), and the styles resolve for it this frame.
        if (!m_Captured && !m_DragActive)
            UpdateHover(m_LastMousePos);

        // The style pass (animations, transitions), then every visible element is keyed: its own fingerprint and the one of
        // everything inside it, with the frame's epoch (what every element's layout and paint read besides its own state). The
        // root's key is the UI's fingerprint, and the layout and paint caches start from the same keys.
        const bool track = m_Incremental || m_VerifyMode;
        const bool layoutCache = m_Incremental && m_LayoutCache;
        const bool paintCache = m_Incremental && m_PaintCache && !scaled;
        {
            const UIGlyphCache& glyphs = UIGlyphCache::Get();
            const Ref<UIFont> defaultFont = UIFont::GetDefault();
            UIStateHasher epoch;
            epoch(viewportSize, static_cast<const void*>(m_Theme.get()), m_Theme->GetVersion(), glyphs.GetGeneration(), glyphs.ResetRequested(),
                  static_cast<uint64_t>(glyphs.GetTextureID()), static_cast<const void*>(defaultFont.get()),
                  defaultFont ? static_cast<uint64_t>(defaultFont->GetAtlasTextureID()) : 0ull);
            UIElement::s_CacheEpoch = epoch.Value();
            ++UIElement::s_KeyPass;
            UIElement::s_FirstIncomplete = nullptr;
            m_TraceNow.clear();
            UIElement::s_Trace = m_TraceStateChanges ? &m_TraceNow : nullptr;
        }
        m_Root->UpdateStylesRecursive(*m_Theme, dt);
        for (const OverlayEntry& ov : m_Overlays)
            if (ov.Element)
                ov.Element->UpdateStylesRecursive(*m_Theme, dt);
        if (track)
        {
            m_Root->KeyTree();
            for (const OverlayEntry& ov : m_Overlays)
                if (ov.Element)
                    ov.Element->KeyTree();
        }
        UIElement::s_Trace = nullptr;

        // An idle frame: nothing came in, the fingerprint is the one the last frame had and `drawList` still holds what it drew --
        // laying out and painting would draw the same, so it is not done (SetIncremental). Verify mode does it and compares.
        bool complete = false;
        const uint64_t before = track ? HashFrame(viewportSize, dt, complete) : 0;
        // (the last frame -- drawn in full, or itself idle -- began from this same fingerprint: a full frame and the syncs after it
        // came back to the state they started from, a fixed point; drawing it again would draw the same and change nothing)
        const bool sameList = &drawList == m_LastOutputList && drawList.GetRevision() == m_LastOutputRevision;
        const bool idle = track && complete && !changed && m_LastFrameStationary && before == m_LastStateHash && sameList;
        m_LastDrawReason = idle ? DrawReason::Idle
                         : !track ? DrawReason::Disabled
                         : changed ? DrawReason::Changed
                         : !complete ? DrawReason::Incomplete
                         : (!m_LastFrameStationary || before != m_LastStateHash) ? DrawReason::StateChanged
                         : DrawReason::DrawListChanged;
        ++m_DrawReasonCounts[static_cast<size_t>(m_LastDrawReason)];
        m_LastStateHash = before;
        m_LastFrameStationary = track && complete;
        m_LastFrameSkipped = false;
        UIDrawList verifyCopy;
        bool verifying = false;
        if (idle && !m_VerifyMode)
        {
            AdvanceHoverTime(dt); // (as the frame would: the tooltip comes on the frame it would have)
            m_LastFrameSkipped = true;
            ++m_SkippedFrames;
            return;
        }
        if (idle)
        {
            verifyCopy = drawList;
            verifying = true;
        }

        // Last frame's list for the paint records: `drawList` holds it when nothing changed it since; otherwise none can be read.
        static std::atomic<uint64_t> s_NextPaintGeneration{ 1 };
        // (the dirty rects compare this frame with the list drawn last, at the revision it was left with)
        const uint64_t baseRevision = m_LastOutputRevision;
        const bool haveBase = paintCache && m_PaintGeneration != 0 && &drawList == m_LastOutputList && drawList.GetRevision() == m_LastOutputRevision &&
                              drawList.GetViewportSize() == glm::max(physicalViewport, glm::vec2(1.0f));
        m_DirtySegments.clear();
        if (haveBase)
            m_PreviousList.SwapContents(drawList);
        else
        {
            m_PaintGeneration = s_NextPaintGeneration.fetch_add(1, std::memory_order_relaxed);
            m_PreviousList.Clear(physicalViewport);
        }
        drawList.Clear(physicalViewport);
        drawList.SetRasterScale(scaled ? m_EffectiveUIScale : 1.0f);
        drawList.SetPixelSnap(m_WholeNumberScale);
        if (scaled)
        {
            drawList.PushUnclampedClipRect({ -1e6f, -1e6f }, { 1e6f, 1e6f });
            drawList.PushForceMSDF();
        }

        UIElement::s_LayoutCache = layoutCache;
        UIElement::s_MeasuredCount = 0;
        UIElement::s_ArrangedCount = 0;
        UIElement::BeginLayoutPass();
        m_Root->Measure();
        m_Root->Arrange({ { 0.0f, 0.0f }, viewportSize });
        for (const OverlayEntry& ov : m_Overlays)
        {
            if (ov.Element)
            {
                ov.Element->Measure();
                ov.Element->Arrange({ { 0.0f, 0.0f }, viewportSize });
            }
        }
        UIElement::EndLayoutPass();
        UIElement::s_LayoutCache = false;
        m_LastMeasured = UIElement::s_MeasuredCount;
        m_LastArranged = UIElement::s_ArrangedCount;

        if (paintCache)
        {
            // Keyed after layout and hover (what paint reads), then painted: what is unchanged is copied from last frame's list.
            UIElement::KeyContext keys;
            keys.Hovered = m_Hovered.get();
            keys.Captured = m_Captured.get();
            keys.Focused = m_Focused.get();
            UIStateHasher pointer;
            pointer(m_LastMousePos, m_Modifiers, s_Modifiers, s_ButtonsHeld);
            keys.PointerHash = pointer.Value();
            m_Root->KeyPaintTree(nullptr, keys);
            for (const OverlayEntry& ov : m_Overlays)
                if (ov.Element)
                    ov.Element->KeyPaintTree(nullptr, keys);

            UIElement::PaintPass pass;
            pass.Out = &drawList;
            pass.Old = &m_PreviousList;
            pass.Theme = m_Theme.get();
            pass.Generation = m_PaintGeneration;
            pass.Segments = &m_DirtySegments;
            // (a drag in flight: elements paint from the pointer and the payload -- nothing is copied while it lasts)
            pass.Replay = !m_DragActive;
            m_Root->PaintCached(pass, 0, 0, 0, true, 0, 0, 0);
            for (const OverlayEntry& ov : m_Overlays)
            {
                if (ov.Options.BackdropColor.a > 0.001f)
                    drawList.AddRoundedRect({ 0.0f, 0.0f }, viewportSize, ov.Options.BackdropColor);
                if (ov.Element)
                    ov.Element->PaintCached(pass, 0, 0, 0, true, 0, 0, 0);
            }
            m_LastPainted = pass.Painted;
            m_LastReplayed = pass.Replayed;

            if (m_VerifyMode && pass.Replayed > 0)
            {
                // Painted again in full: the copied elements must have drawn exactly what painting them draws.
                ++m_VerifiedFrames;
                UIDrawList full;
                full.Clear(viewportSize);
                m_Root->PaintRecursive(full, *m_Theme);
                for (const OverlayEntry& ov : m_Overlays)
                {
                    if (ov.Options.BackdropColor.a > 0.001f)
                        full.AddRoundedRect({ 0.0f, 0.0f }, viewportSize, ov.Options.BackdropColor);
                    if (ov.Element)
                        ov.Element->PaintRecursive(full, *m_Theme);
                }
                const auto& prims = drawList.GetPrimitives();
                const auto& clips = drawList.GetClipRects();
                const auto& fullPrims = full.GetPrimitives();
                const auto& fullClips = full.GetClipRects();
                const bool same = prims.size() == fullPrims.size() && clips.size() == fullClips.size() &&
                                  (prims.empty() || std::memcmp(prims.data(), fullPrims.data(), prims.size() * sizeof(UIPrimitive)) == 0) &&
                                  (clips.empty() || std::memcmp(clips.data(), fullClips.data(), clips.size() * sizeof(UIClipRect)) == 0);
                if (!same)
                {
                    ++m_VerifyFailures;
                    size_t firstDiff = 0;
                    while (firstDiff < std::min(prims.size(), fullPrims.size()) &&
                           std::memcmp(&prims[firstDiff], &fullPrims[firstDiff], sizeof(UIPrimitive)) == 0)
                        ++firstDiff;
                    LogMessage(LogLevel::Error, "UIContext verify: copied elements drew differently (" + std::to_string(prims.size()) + " primitives, painted in full " +
                                                    std::to_string(fullPrims.size()) + ", first difference at " + std::to_string(firstDiff) + ")");
                }
            }
        }
        else
        {
            m_Root->PaintRecursive(drawList, *m_Theme);
            for (const OverlayEntry& ov : m_Overlays)
            {
                if (ov.Options.BackdropColor.a > 0.001f)
                    drawList.AddRoundedRect({ 0.0f, 0.0f }, viewportSize, ov.Options.BackdropColor);
                if (ov.Element)
                    ov.Element->PaintRecursive(drawList, *m_Theme);
            }
            m_PaintGeneration = 0; // (no records from this frame: the next one paints everything)
            m_LastPainted = 0;
            m_LastReplayed = 0;
        }

        const uint32_t treePrimCount = static_cast<uint32_t>(drawList.GetPrimitives().size()); // (then what the context draws on top)
        AdvanceHoverTime(dt);
        if (m_Hovered && !m_Captured)
        {
            if (m_HoverTime >= kTooltipDelay)
            {
                std::string_view tip;
                for (UIElement* cur = m_Hovered.get(); cur != nullptr; cur = cur->GetParent())
                {
                    if (!cur->Tooltip.empty())
                    {
                        tip = cur->Tooltip;
                        break;
                    }
                }
                if (!tip.empty())
                {
                    const UIStyleBox tipStyle = m_Theme ? m_Theme->Resolve("Tooltip", "", UIState::Normal) : UIStyleBox{};
                    const float fontSize = tipStyle.FontSize > 0.0f ? tipStyle.FontSize : 18.0f;
                    const UIVec2 pad{ tipStyle.Padding.Left > 0.0f ? tipStyle.Padding.Left : fontSize * 0.75f,
                                      tipStyle.Padding.Top > 0.0f ? tipStyle.Padding.Top : fontSize * 0.45f };
                    // A long tooltip wraps: no wider than the style's max_width (default 320), nor the window.
                    const float maxBox = std::min(tipStyle.MaxWidth > 0.0f ? tipStyle.MaxWidth : 320.0f, viewportSize.x - 12.0f);
                    // (kept in a string: WrapText returns a new one -- a string_view of it pointed at freed memory, drawn as "???")
                    const std::string wrapped = UILabel::WrapText(tip, nullptr, fontSize, std::max(40.0f, maxBox - pad.x * 2.0f));
                    tip = wrapped;
                    const UIVec2 textSize = UILabel::MeasureText(tip, nullptr, fontSize);
                    const UIVec2 boxSize{ textSize.x + pad.x * 2.0f, textSize.y + pad.y * 2.0f };
                    UIVec2 pos{ m_LastMousePos.x + fontSize * 1.1f, m_LastMousePos.y + fontSize * 1.4f };
                    if (pos.x + boxSize.x > viewportSize.x - 6.0f)
                        pos.x = std::max(6.0f, viewportSize.x - boxSize.x - 6.0f);
                    if (pos.y + boxSize.y > viewportSize.y - 6.0f)
                        pos.y = std::max(6.0f, m_LastMousePos.y - boxSize.y - 8.0f);

                    drawList.AddRoundedRect(
                        pos,
                        pos + boxSize,
                        tipStyle.FillColor,
                        { tipStyle.CornerRadius.TopLeft, tipStyle.CornerRadius.TopRight, tipStyle.CornerRadius.BottomRight, tipStyle.CornerRadius.BottomLeft },
                        tipStyle.BorderThickness > 0.0f ? tipStyle.BorderThickness : 1.0f,
                        tipStyle.BorderColor,
                        tipStyle.ShadowColor,
                        tipStyle.ShadowOffset,
                        tipStyle.ShadowBlur
                    );
                    drawList.AddText(tip, nullptr, pos + pad, fontSize, tipStyle.TextColor);
                }
            }
        }

        if (m_DragActive)
        {
            const UIStyleBox tipStyle = m_Theme ? m_Theme->Resolve("Tooltip", "", UIState::Normal) : UIStyleBox{};
            const UIColor accent = m_Theme ? m_Theme->GetToken("Accent", { 0.259f, 0.529f, 0.961f, 1.0f }) : UIColor{ 0.259f, 0.529f, 0.961f, 1.0f };
            UIElement* target = HitTestLayers(m_LastMousePos);
            for (UIElement* cur = target; cur != nullptr; cur = cur->GetParent())
            {
                if (cur->OnDrop && (cur->AcceptedDropType.empty() || cur->AcceptedDropType == m_ActivePayload.Type) && (!cur->CanDrop || cur->CanDrop(m_ActivePayload)))
                {
                    const UIRect& tb = cur->GetBounds();
                    drawList.AddRoundedRect(
                        tb.Min,
                        tb.Max,
                        { accent.r, accent.g, accent.b, 0.14f },
                        glm::vec4(tipStyle.CornerRadius.TopLeft),
                        2.0f,
                        accent
                    );
                    break;
                }
            }

            const std::string label = m_ActivePayload.Text.empty() ? m_ActivePayload.Type : m_ActivePayload.Text;
            const Ref<UIFont> font = UIFont::GetDefault();
            const float fontSize = tipStyle.FontSize > 0.0f ? tipStyle.FontSize : 18.0f;
            const UIVec2 pad{ fontSize * 0.75f, fontSize * 0.45f };
            const UIVec2 textSize = UILabel::MeasureText(label, font, fontSize);
            const UIVec2 boxPos = m_LastMousePos + UIVec2{ fontSize * 1.1f, fontSize * 1.1f };
            const UIVec2 boxSize{ textSize.x + pad.x * 2.0f, textSize.y + pad.y * 2.0f };
            drawList.AddRoundedRect(
                boxPos,
                boxPos + boxSize,
                tipStyle.FillColor,
                glm::vec4(tipStyle.CornerRadius.TopLeft),
                1.5f,
                accent
            );
            drawList.AddText(label, font, boxPos + pad, fontSize, tipStyle.TextColor);
        }

        PaintToasts(drawList, viewportSize, dt);
        if (scaled)
        {
            drawList.PopForceMSDF();
            drawList.PopClipRect();
            drawList.TransformRange(0, 1, { 0.0f, 0.0f }, { 0.0f, 0.0f }, { m_EffectiveUIScale, m_EffectiveUIScale }, 1.0f);
        }
        drawList.SetRasterScale(1.0f);
        drawList.SetPixelSnap(false);

        UpdateDirtyRects(drawList, haveBase, treePrimCount);
        m_DirtyBaseRevision = baseRevision;
        m_LastTreePrimCount = treePrimCount;
        m_LastOutputList = &drawList;
        m_LastOutputRevision = drawList.GetRevision();

        if (verifying)
        {
            ++m_VerifiedFrames;
            const auto& prims = drawList.GetPrimitives();
            const auto& clips = drawList.GetClipRects();
            const auto& keptPrims = verifyCopy.GetPrimitives();
            const auto& keptClips = verifyCopy.GetClipRects();
            const bool sameList = prims.size() == keptPrims.size() && clips.size() == keptClips.size() &&
                                  drawList.GetViewportSize() == verifyCopy.GetViewportSize() &&
                                  (prims.empty() || std::memcmp(prims.data(), keptPrims.data(), prims.size() * sizeof(UIPrimitive)) == 0) &&
                                  (clips.empty() || std::memcmp(clips.data(), keptClips.data(), clips.size() * sizeof(UIClipRect)) == 0);
            // (and nothing the fingerprint covers changed during the frame: the next one may be skipped on it)
            bool overlaysHold = true;
            for (const OverlayEntry& ov : m_Overlays)
                if (ov.Element && !ov.Element->OwnKeysHold())
                    overlaysHold = false;
            const bool sameState = m_Root->OwnKeysHold() && overlaysHold;
            if (!sameList || !sameState)
            {
                ++m_VerifyFailures;
                size_t firstDiff = 0;
                while (firstDiff < std::min(prims.size(), keptPrims.size()) &&
                       std::memcmp(&prims[firstDiff], &keptPrims[firstDiff], sizeof(UIPrimitive)) == 0)
                    ++firstDiff;
                LogMessage(LogLevel::Error, "UIContext verify: an idle frame drew differently (" + std::to_string(prims.size()) + " primitives, kept " +
                                                std::to_string(keptPrims.size()) + ", first difference at " + std::to_string(firstDiff) +
                                                (!sameState ? "; the fingerprint changed during the frame" : "") + ")");
            }
        }
    }

    void UIContext::UpdateDirtyRects(const UIDrawList& drawList, bool haveBase, uint32_t treePrimCount)
    {
        // What changed between last frame's list (m_PreviousList) and this one, in pixels. Elements copied from the last frame are
        // the same primitives under the same clips in the same order (UIElement::PaintCached): a pixel that only they touch, in both
        // lists, keeps its colour. Every other primitive -- painted this frame, or in the last frame's list and gone -- marks what it
        // can change (UIDrawList::PrimitiveExtent). What the context draws on top (tooltip, drag, toasts) is compared as a whole.
        m_DirtyRects.clear();
        m_DirtyFull = true;
        if (!haveBase)
            return;
        const UIDrawList& old = m_PreviousList;
        const auto& prims = drawList.GetPrimitives();
        const auto& clips = drawList.GetClipRects();
        const auto& oldPrims = old.GetPrimitives();
        const auto& oldClips = old.GetClipRects();
        const uint32_t oldTreeEnd = std::min<uint32_t>(m_LastTreePrimCount, static_cast<uint32_t>(oldPrims.size()));

        std::vector<UIRect> rects;
        const auto mark = [&rects](const UIPrimitive& prim, const std::vector<UIClipRect>& clipRects)
        {
            if (prim.clipIndex >= clipRects.size())
                return;
            const UIRect extent = UIDrawList::PrimitiveExtent(prim, clipRects[prim.clipIndex]);
            if (extent.Max.x > extent.Min.x && extent.Max.y > extent.Min.y)
                rects.push_back(extent);
        };
        // The same primitive: every byte but the clip index, and the clip it names has the same rect.
        const auto same = [&](const UIPrimitive& a, const UIPrimitive& b)
        {
            if (a.clipIndex >= clips.size() || b.clipIndex >= oldClips.size() ||
                std::memcmp(&clips[a.clipIndex], &oldClips[b.clipIndex], sizeof(UIClipRect)) != 0)
                return false;
            UIPrimitive x = a, y = b;
            x.clipIndex = y.clipIndex = 0;
            return std::memcmp(&x, &y, sizeof(UIPrimitive)) == 0;
        };
        // A run painted this frame against the run it replaces: what it begins and ends with unchanged (the backgrounds of the
        // containers around a changed element, painted again as they were) changes no pixel -- the order of everything else is as it
        // was. The rest, then and now, marks what it can change.
        const auto markRun = [&](uint32_t first, uint32_t end, uint32_t oldFirst, uint32_t oldEnd)
        {
            while (first < end && oldFirst < oldEnd && same(prims[first], oldPrims[oldFirst]))
                ++first, ++oldFirst;
            while (first < end && oldFirst < oldEnd && same(prims[end - 1], oldPrims[oldEnd - 1]))
                --end, --oldEnd;
            for (uint32_t i = first; i < end; ++i)
                mark(prims[i], clips);
            for (uint32_t i = oldFirst; i < oldEnd; ++i)
                mark(oldPrims[i], oldClips);
        };
        uint32_t cursor = 0, oldCursor = 0;
        for (const UIElement::PaintPass::Segment& segment : m_DirtySegments)
        {
            if (segment.OldFirst < oldCursor || segment.OldFirst + segment.Count > oldTreeEnd)
                return; // (copied out of their old order -- children reordered: their stacking changed; drawn in full)
            markRun(cursor, segment.NewFirst, oldCursor, segment.OldFirst);
            cursor = segment.NewFirst + segment.Count;
            oldCursor = segment.OldFirst + segment.Count;
        }
        markRun(cursor, treePrimCount, oldCursor, oldTreeEnd);
        // (on top -- tooltip, drag, toasts -- the same way)
        markRun(treePrimCount, static_cast<uint32_t>(prims.size()), oldTreeEnd, static_cast<uint32_t>(oldPrims.size()));

        // A few rects: each joins the one it grows least (an overlapping one first) once there are kMaxDirtyRects; half the viewport
        // or more is drawn in full.
        constexpr size_t kMaxDirtyRects = 16;
        const auto area = [](const UIRect& r) { return (r.Max.x - r.Min.x) * (r.Max.y - r.Min.y); };
        const auto unite = [](const UIRect& a, const UIRect& b) { return UIRect{ glm::min(a.Min, b.Min), glm::max(a.Max, b.Max) }; };
        const auto overlaps = [](const UIRect& a, const UIRect& b)
        { return a.Min.x <= b.Max.x && b.Min.x <= a.Max.x && a.Min.y <= b.Max.y && b.Min.y <= a.Max.y; };
        for (const UIRect& rect : rects)
        {
            UIRect merged = rect;
            // (absorb every rect it touches, again until none: the list stays disjoint)
            for (bool again = true; again;)
            {
                again = false;
                for (size_t i = 0; i < m_DirtyRects.size(); ++i)
                {
                    if (overlaps(m_DirtyRects[i], merged))
                    {
                        merged = unite(merged, m_DirtyRects[i]);
                        m_DirtyRects[i] = m_DirtyRects.back();
                        m_DirtyRects.pop_back();
                        again = true;
                        break;
                    }
                }
            }
            if (m_DirtyRects.size() < kMaxDirtyRects)
            {
                m_DirtyRects.push_back(merged);
                continue;
            }
            size_t best = 0;
            float bestGrowth = 0.0f;
            for (size_t i = 0; i < m_DirtyRects.size(); ++i)
            {
                const float growth = area(unite(m_DirtyRects[i], merged)) - area(m_DirtyRects[i]);
                if (i == 0 || growth < bestGrowth)
                {
                    best = i;
                    bestGrowth = growth;
                }
            }
            m_DirtyRects[best] = unite(m_DirtyRects[best], merged);
        }
        // (a rect grown at the cap may reach others: joined until they are disjoint)
        for (bool again = true; again;)
        {
            again = false;
            for (size_t i = 0; i < m_DirtyRects.size() && !again; ++i)
                for (size_t j = i + 1; j < m_DirtyRects.size() && !again; ++j)
                    if (overlaps(m_DirtyRects[i], m_DirtyRects[j]))
                    {
                        m_DirtyRects[i] = unite(m_DirtyRects[i], m_DirtyRects[j]);
                        m_DirtyRects[j] = m_DirtyRects.back();
                        m_DirtyRects.pop_back();
                        again = true;
                    }
        }
        float total = 0.0f;
        for (const UIRect& rect : m_DirtyRects)
            total += area(rect);
        const glm::vec2 viewport = drawList.GetViewportSize();
        if (total >= 0.5f * viewport.x * viewport.y)
        {
            m_DirtyRects.clear();
            return;
        }
        m_DirtyFull = false;
    }

    void UIContext::AdvanceHoverTime(float dt)
    {
        if (m_Hovered && !m_Captured)
            m_HoverTime += dt;
        else
            m_HoverTime = 0.0f;
    }

    bool UIContext::TooltipVisibleThisFrame(float dt) const
    {
        // What the frame's tooltip code decides: the pointer resting long enough (the timer as the frame advances it) on an element
        // with a tooltip, it or an ancestor. The timer itself is not fingerprinted: a skipped frame advances it the same way.
        if (!m_Hovered || m_Captured || m_HoverTime + dt < kTooltipDelay)
            return false;
        for (const UIElement* cur = m_Hovered.get(); cur != nullptr; cur = cur->GetParent())
        {
            if (!cur->Tooltip.empty())
                return true;
        }
        return false;
    }

    uint64_t UIContext::HashFrame(const UIVec2& viewportSize, float dt, bool& complete)
    {
        UIStateHasher h;
        const UIGlyphCache& glyphs = UIGlyphCache::Get();
        const Ref<UIFont> defaultFont = UIFont::GetDefault();
        h(viewportSize, static_cast<const void*>(m_Theme.get()), m_Theme ? m_Theme->GetVersion() : 0ull, glyphs.GetGeneration(),
          glyphs.ResetRequested(), static_cast<uint64_t>(glyphs.GetTextureID()), static_cast<const void*>(defaultFont.get()),
          defaultFont ? static_cast<uint64_t>(defaultFont->GetAtlasTextureID()) : 0ull);
        h(static_cast<const void*>(m_Hovered.get()), static_cast<const void*>(m_Captured.get()), static_cast<const void*>(m_Focused.get()),
          m_LastMousePos, m_Modifiers, s_Modifiers, s_ButtonsHeld, TooltipVisibleThisFrame(dt), m_DragPending, m_DragActive, m_DragOrigin,
          m_ActivePayload.Type, m_ActivePayload.Text, m_ActivePayload.UserId, m_ActivePayload.Ids, m_ToastBottomInset);
        h.Add(m_Toasts.size());
        for (const ToastItem& toast : m_Toasts)
            h(toast.Note.Severity, toast.Note.Title, toast.Note.Message, toast.Note.DurationSeconds, toast.Remaining, toast.Age, toast.HasAccent,
              toast.Accent, toast.Bounds);
        const uint64_t contextHash = h.Value();
        // (the trees: their keys from the style pass -- every visible element's own fingerprint and the ones inside)
        h(static_cast<const void*>(m_Root.get()), m_Overlays.size(), m_DpiScale, m_EffectiveUIScale);
        bool treesKeyed = true;
        auto hashTreeRoot = [&](const UIElement* tree)
        {
            if (!tree)
                return;
            h(tree->Visible, tree->Visibility, tree->m_TreeKey);
            treesKeyed = treesKeyed && (tree->IsCollapsed() || (tree->m_TreeKeyed && tree->m_KeyPass == UIElement::s_KeyPass));
        };
        hashTreeRoot(m_Root.get());
        for (const OverlayEntry& ov : m_Overlays)
        {
            h(static_cast<const void*>(ov.Element.get()), ov.Options.BackdropColor);
            hashTreeRoot(ov.Element.get());
        }
        if (!treesKeyed)
        {
            h.Complete = false;
            h.IncompleteType = UIElement::s_FirstIncomplete;
        }
        if (m_TraceStateChanges)
        {
            // (the context's own state as one entry, then every element whose own fingerprint is new or changed)
            m_TraceNow.emplace_back(static_cast<const void*>(this), contextHash);
            std::string changes;
            int listed = 0;
            for (const auto& [element, hash] : m_TraceNow)
            {
                const auto found = std::find_if(m_TraceLast.begin(), m_TraceLast.end(), [element](const auto& e) { return e.first == element; });
                if (found != m_TraceLast.end() && found->second == hash)
                    continue;
                if (++listed > 8)
                    continue;
                if (element == this)
                    changes += " [context state]";
                else
                {
                    const auto* e = static_cast<const UIElement*>(element);
                    changes += " [" + ClassName(typeid(*e)) + " '" + e->StyleClass + "'" + (e->Name.empty() ? "" : " " + e->Name) + "]";
                }
            }
            if (listed > 0)
                LogMessage(LogLevel::Info, "UIContext trace: " + std::to_string(listed) + " changed:" + changes);
            m_TraceLast.swap(m_TraceNow);
        }
        complete = h.Complete;
        if (h.IncompleteType != m_IncompleteType)
            m_IncompleteClassName = h.IncompleteType ? ClassName(*h.IncompleteType) : std::string();
        m_IncompleteType = h.IncompleteType;
        return h.Value();
    }

    void UIContext::PaintToasts(UIDrawList& drawList, const UIVec2& viewportSize, float dt)
    {
        if (m_Toasts.empty())
            return;

        for (auto& toast : m_Toasts)
        {
            if (toast.Age < 1.0f)
                toast.Age = std::min(1.0f, toast.Age + dt);
            if (!toast.Bounds.Contains(m_LastMousePos))
                toast.Remaining -= dt;
        }
        std::erase_if(m_Toasts, [](const ToastItem& t) { return t.Remaining <= 0.0f; });
        if (m_Toasts.empty())
            return;

        const UIStyleBox card = m_Theme ? m_Theme->Resolve("Tooltip", "", UIState::Normal) : UIStyleBox{};
        const Ref<UIFont> font = UIFont::GetDefault();
        constexpr float kTitleSize = 15.5f;
        constexpr float kMessageSize = 13.5f;
        constexpr float kWidth = 340.0f;
        constexpr float kMargin = 14.0f;
        constexpr float kPad = 12.0f;
        constexpr float kIcon = 18.0f;
        const float width = std::min(kWidth, std::max(160.0f, viewportSize.x - kMargin * 2.0f));
        const float textWidth = width - kPad * 3.0f - kIcon - 4.0f;
        const UIColor text = m_Theme ? m_Theme->GetToken("Text", card.TextColor) : card.TextColor;
        const UIColor muted = m_Theme ? m_Theme->GetToken("TextMuted", card.TextColor) : card.TextColor;

        float bottom = viewportSize.y - kMargin - m_ToastBottomInset;
        for (int i = static_cast<int>(m_Toasts.size()) - 1; i >= 0; --i)
        {
            ToastItem& t = m_Toasts[static_cast<size_t>(i)];
            UIColor accent = t.Accent;
            if (!t.HasAccent)
            {
                switch (t.Note.Severity)
                {
                case UINotificationSeverity::Success: accent = m_Theme ? m_Theme->GetToken("Success", { 0.24f, 0.68f, 0.48f, 1.0f }) : UIColor{ 0.24f, 0.68f, 0.48f, 1.0f }; break;
                case UINotificationSeverity::Warning: accent = m_Theme ? m_Theme->GetToken("Warning", { 0.85f, 0.62f, 0.22f, 1.0f }) : UIColor{ 0.85f, 0.62f, 0.22f, 1.0f }; break;
                case UINotificationSeverity::Error:   accent = m_Theme ? m_Theme->GetToken("Danger", { 0.84f, 0.31f, 0.33f, 1.0f }) : UIColor{ 0.84f, 0.31f, 0.33f, 1.0f }; break;
                default:                              accent = m_Theme ? m_Theme->GetToken("Accent", { 0.26f, 0.53f, 0.96f, 1.0f }) : UIColor{ 0.26f, 0.53f, 0.96f, 1.0f }; break;
                }
            }

            const std::string title = UILabel::ElideText(t.Note.Title, font, kTitleSize, textWidth);
            const std::string message = t.Note.Message.empty() ? std::string() : UILabel::WrapText(t.Note.Message, font, kMessageSize, textWidth);
            const float titleH = UILabel::MeasureText(title.empty() ? " " : title, font, kTitleSize).y;
            const float messageH = message.empty() ? 0.0f : UILabel::MeasureText(message, font, kMessageSize).y + 3.0f;
            const float height = kPad * 2.0f + std::max(kIcon, titleH + messageH);

            const float in = std::clamp(t.Age / 0.18f, 0.0f, 1.0f);
            const float alpha = std::min(in, std::clamp(t.Remaining / 0.35f, 0.0f, 1.0f));
            const float slide = (1.0f - in) * 14.0f;
            const UIVec2 min{ viewportSize.x - kMargin - width, bottom - height + slide };
            const UIVec2 max{ min.x + width, min.y + height };
            t.Bounds = { min, max };

            auto fade = [alpha](UIColor c) { c.a *= alpha; return c; };
            drawList.AddRoundedRect(min, max, fade(card.FillColor), glm::vec4(6.0f), 1.0f, fade(card.BorderColor),
                                    fade({ 0.0f, 0.0f, 0.0f, 0.45f }), { 0.0f, 4.0f }, 14.0f);
            drawList.AddRoundedRect({ min.x + 1.0f, min.y + 1.0f }, { min.x + 4.0f, max.y - 1.0f }, fade(accent), { 5.0f, 0.0f, 0.0f, 5.0f });

            const UIVec2 iconCenter{ min.x + kPad + 3.0f + kIcon * 0.5f, min.y + kPad + kIcon * 0.5f };
            drawList.AddRoundedRect(iconCenter - UIVec2{ kIcon * 0.5f }, iconCenter + UIVec2{ kIcon * 0.5f }, fade(accent), glm::vec4(kIcon * 0.5f));
            const UIColor mark = fade({ 1.0f, 1.0f, 1.0f, 1.0f });
            const float r = kIcon * 0.24f;
            switch (t.Note.Severity)
            {
            case UINotificationSeverity::Success:
                Icons::DrawSegment(drawList, iconCenter + UIVec2{ -r, 0.0f }, iconCenter + UIVec2{ -r * 0.25f, r * 0.75f }, 1.8f, mark);
                Icons::DrawSegment(drawList, iconCenter + UIVec2{ -r * 0.25f, r * 0.75f }, iconCenter + UIVec2{ r * 1.1f, -r * 0.8f }, 1.8f, mark);
                break;
            case UINotificationSeverity::Error:
                Icons::DrawSegment(drawList, iconCenter + UIVec2{ -r, -r }, iconCenter + UIVec2{ r, r }, 1.8f, mark);
                Icons::DrawSegment(drawList, iconCenter + UIVec2{ -r, r }, iconCenter + UIVec2{ r, -r }, 1.8f, mark);
                break;
            case UINotificationSeverity::Warning:
                Icons::DrawSegment(drawList, iconCenter + UIVec2{ 0.0f, -r * 1.2f }, iconCenter + UIVec2{ 0.0f, r * 0.3f }, 2.0f, mark);
                drawList.AddRoundedRect(iconCenter + UIVec2{ -1.2f, r * 0.8f }, iconCenter + UIVec2{ 1.2f, r * 0.8f + 2.4f }, mark, glm::vec4(1.2f));
                break;
            default:
                drawList.AddRoundedRect(iconCenter + UIVec2{ -1.2f, -r * 1.3f }, iconCenter + UIVec2{ 1.2f, -r * 1.3f + 2.4f }, mark, glm::vec4(1.2f));
                Icons::DrawSegment(drawList, iconCenter + UIVec2{ 0.0f, -r * 0.3f }, iconCenter + UIVec2{ 0.0f, r * 1.2f }, 2.0f, mark);
                break;
            }

            const float textX = min.x + kPad * 2.0f + kIcon + 4.0f;
            drawList.AddText(title, font, { textX, min.y + kPad + std::max(0.0f, (kIcon - titleH) * 0.5f) - (message.empty() ? 0.0f : 1.0f) }, kTitleSize, fade(text));
            if (!message.empty())
                drawList.AddText(message, font, { textX, min.y + kPad + titleH + 3.0f }, kMessageSize, fade(muted));

            bottom = min.y - 8.0f;
        }
    }
}

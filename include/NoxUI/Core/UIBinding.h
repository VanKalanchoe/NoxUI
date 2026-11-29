#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "NoxUI/Core/UIRef.h"
#include "NoxUI/Widgets/UICheckBox.h"
#include "NoxUI/Widgets/UILabel.h"
#include "NoxUI/Widgets/UIProgressBar.h"
#include "NoxUI/Widgets/UISlider.h"
#include "NoxUI/Widgets/UIToggleSwitch.h"

namespace NoxUI
{
    // Lightweight reactive value (MVVM ViewModel property).
    // Subscribers are guarded by WeakRef<UIElement> when bound to widgets, so bindings auto-clean when widgets are destroyed.
    template <typename T>
    class Observable
    {
    public:
        Observable() = default;
        explicit Observable(T initial) : m_Value(std::move(initial)) {}

        const T& Get() const { return m_Value; }
        operator const T&() const { return m_Value; }

        void Set(T next)
        {
            if (m_Value == next)
                return;
            m_Value = std::move(next);
            Notify();
        }

        Observable& operator=(T next)
        {
            Set(std::move(next));
            return *this;
        }

        // Subscribes a callback tied to a UIElement's lifetime (auto-pruned when element expires).
        template <typename ElementT, typename Fn>
        void Bind(const Ref<ElementT>& target, Fn&& apply, bool invokeImmediately = true)
        {
            if (!target)
                return;
            if (invokeImmediately)
                apply(*target, m_Value);
            WeakRef<ElementT> weak(target);
            m_Listeners.push_back([weak, fn = std::forward<Fn>(apply)](const T& v) -> bool
            {
                Ref<ElementT> locked = weak.Lock();
                if (!locked)
                    return false;
                fn(*locked, v);
                return true;
            });
        }

        void Subscribe(std::function<void(const T&)> fn)
        {
            m_Listeners.push_back([f = std::move(fn)](const T& v) -> bool
            {
                f(v);
                return true;
            });
        }

        size_t ListenerCount() const { return m_Listeners.size(); }

    private:
        void Notify()
        {
            for (size_t i = 0; i < m_Listeners.size();)
            {
                if (m_Listeners[i](m_Value))
                    ++i;
                else
                    m_Listeners.erase(m_Listeners.begin() + static_cast<ptrdiff_t>(i));
            }
        }

        T m_Value{};
        std::vector<std::function<bool(const T&)>> m_Listeners;
    };

    // One-line reactive binding helpers for common widgets.
    inline void BindText(Observable<std::string>& source, const Ref<UILabel>& label)
    {
        source.Bind(label, [](UILabel& l, const std::string& v) { l.Text = v; });
    }

    inline void BindProgress(Observable<float>& source, const Ref<UIProgressBar>& bar)
    {
        source.Bind(bar, [](UIProgressBar& b, const float& v) { b.SetFraction(v); });
    }

    inline void BindVisible(Observable<bool>& source, const Ref<UIElement>& element)
    {
        source.Bind(element, [](UIElement& e, const bool& v) { e.Visible = v; });
    }

    // Two-way binding between an Observable<float> and a UISlider.
    inline void BindTwoWay(Observable<float>& source, const Ref<UISlider>& slider)
    {
        if (!slider)
            return;
        source.Bind(slider, [](UISlider& s, const float& v) { s.Value = v; });
        slider->OnChanged = [&source](float v) { source.Set(v); };
    }

    // Two-way binding between an Observable<bool> and a UICheckBox / UIToggleSwitch.
    inline void BindTwoWay(Observable<bool>& source, const Ref<UICheckBox>& cb)
    {
        if (!cb)
            return;
        source.Bind(cb, [](UICheckBox& c, const bool& v) { c.Checked = v; });
        cb->OnChanged = [&source](bool v) { source.Set(v); };
    }

    inline void BindTwoWay(Observable<bool>& source, const Ref<UIToggleSwitch>& sw)
    {
        if (!sw)
            return;
        source.Bind(sw, [](UIToggleSwitch& s, const bool& v) { s.SetChecked(v, false); });
        sw->OnToggled = [&source](bool v) { source.Set(v); };
    }
}

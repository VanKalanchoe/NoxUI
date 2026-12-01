#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "NoxUI/Core/UIRef.h"
#include "NoxUI/Core/UIReflection.h"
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

    // Dynamic MVVM DataContext (Design-Time & Runtime Data Binding, Commands, List Sources, and JSON/YAML persistence).
    struct UIPropertyBinding
    {
        std::string ElementName;
        std::string PropertyName; // e.g. "Text", "Progress", "Value", "Checked", "Opacity"
        std::string DataKey;      // e.g. "PlayerName", "Health"
    };

    class UIDataContext
    {
    public:
        using DataRow = std::unordered_map<std::string, std::string>;
        using CommandHandler = std::function<void(const std::string& param)>;
        using CommandMap = std::unordered_map<std::string, CommandHandler>;

        UIDataContext() : m_Commands(std::make_shared<CommandMap>()), m_Alive(std::make_shared<bool>(true)) {}
        UIDataContext(const UIDataContext& other)
            : m_Values(other.m_Values), m_Items(other.m_Items), m_Bindings(other.m_Bindings),
              m_Commands(other.m_Commands ? other.m_Commands : std::make_shared<CommandMap>()),
              m_CommandRevision(other.m_CommandRevision), m_Alive(std::make_shared<bool>(true)) {}
        UIDataContext& operator=(const UIDataContext& other)
        {
            if (this != &other)
            {
                m_Values = other.m_Values;
                m_Items = other.m_Items;
                m_Bindings = other.m_Bindings;
                m_Commands = other.m_Commands ? other.m_Commands : std::make_shared<CommandMap>();
                m_CommandRevision = other.m_CommandRevision;
            }
            return *this;
        }
        UIDataContext(UIDataContext&&) noexcept = default;
        UIDataContext& operator=(UIDataContext&&) noexcept = default;
        ~UIDataContext() { if (m_Alive) *m_Alive = false; }

        void Clear()
        {
            m_Values.clear();
            m_Items.clear();
        }

        // Scalar key-value data ({Binding Key})
        void Set(const std::string& key, std::string value)
        {
            m_Values[key] = std::move(value);
        }

        bool Remove(const std::string& key)
        {
            return m_Values.erase(key) > 0;
        }

        std::string Get(std::string_view key, std::string_view fallback = {}) const
        {
            if (auto it = m_Values.find(std::string(key)); it != m_Values.end())
                return it->second;
            return std::string(fallback);
        }

        const std::unordered_map<std::string, std::string>& GetValues() const { return m_Values; }

        // Dynamic list / table data (<ItemsRepeater ItemsSource="Inventory">)
        void SetItems(const std::string& key, std::vector<DataRow> rows)
        {
            m_Items[key] = std::move(rows);
        }

        bool RemoveItems(const std::string& key)
        {
            return m_Items.erase(key) > 0;
        }

        const std::vector<DataRow>* GetItems(std::string_view key) const
        {
            if (auto it = m_Items.find(std::string(key)); it != m_Items.end())
                return &it->second;
            return nullptr;
        }

        const std::unordered_map<std::string, std::vector<DataRow>>& GetAllItems() const { return m_Items; }

        // Declarative MVVM Commands (Command="UseItem" CommandParameter="{Binding Id}")
        void BindCommand(const std::string& name, CommandHandler handler)
        {
            if (!m_Commands)
                m_Commands = std::make_shared<CommandMap>();
            (*m_Commands)[name] = std::move(handler);
            ++m_CommandRevision;
        }

        void BindCommand(const std::string& name, std::function<void()> handler)
        {
            BindCommand(name, [fn = std::move(handler)](const std::string&) { if (fn) fn(); });
        }

        void UnbindCommand(const std::string& name)
        {
            if (m_Commands)
                m_Commands->erase(name);
            ++m_CommandRevision;
        }

        bool HasCommand(std::string_view name) const
        {
            return m_Commands && m_Commands->find(std::string(name)) != m_Commands->end();
        }

        bool ExecuteCommand(std::string_view name, const std::string& param = {}) const
        {
            if (!m_Commands)
                return false;
            if (auto it = m_Commands->find(std::string(name)); it != m_Commands->end() && it->second)
            {
                it->second(param);
                return true;
            }
            return false;
        }

        // Imperative property bindings
        void BindProperty(std::string elementName, std::string propertyName, std::string dataKey)
        {
            for (UIPropertyBinding& b : m_Bindings)
            {
                if (b.ElementName == elementName && b.PropertyName == propertyName)
                {
                    b.DataKey = std::move(dataKey);
                    return;
                }
            }
            m_Bindings.push_back({ std::move(elementName), std::move(propertyName), std::move(dataKey) });
        }

        void UnbindProperty(std::string_view elementName, std::string_view propertyName)
        {
            m_Bindings.erase(
                std::remove_if(m_Bindings.begin(), m_Bindings.end(), [&](const UIPropertyBinding& b)
                {
                    return b.ElementName == elementName && b.PropertyName == propertyName;
                }),
                m_Bindings.end());
        }

        const std::vector<UIPropertyBinding>& GetBindings() const { return m_Bindings; }

        static UIElement* FindByName(UIElement* root, std::string_view name)
        {
            if (!root || name.empty()) return nullptr;
            if (root->Name == name) return root;
            for (const auto& ch : root->GetChildren())
                if (UIElement* found = FindByName(ch.get(), name))
                    return found;
            return nullptr;
        }

        // Design-time & runtime JSON/YAML persistence (JSON is valid YAML 1.2).
        // Scalars -> Set(key, val), nested objects -> dot-flattened keys, arrays -> SetItems(key, rows).
        bool LoadFromString(std::string_view jsonOrYaml, std::string* outError = nullptr);
        bool LoadFromFile(const std::filesystem::path& path, std::string* outError = nullptr);
        std::string SaveToJsonString() const;
        bool SaveToFile(const std::filesystem::path& path) const;

        // Applies declarative {Binding Key}, Command handlers, ItemsRepeater templates, and imperative bindings to the tree.
        void ApplyToTree(UIElement* root) const;

    private:
        std::unordered_map<std::string, std::string> m_Values;
        std::unordered_map<std::string, std::vector<DataRow>> m_Items;
        std::vector<UIPropertyBinding> m_Bindings;
        std::shared_ptr<CommandMap> m_Commands;
        uint64_t m_CommandRevision = 1;
        std::shared_ptr<bool> m_Alive;
    };
}

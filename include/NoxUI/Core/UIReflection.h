#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    enum class UIPropKind : uint8_t
    {
        Bool = 0,
        Int,
        Float,
        String,
        Vec2,
        Color,
        Thickness
    };

    // Lightweight, editor- and serializer-friendly property descriptor for UIElement & subclasses.
    struct UIPropertyDesc
    {
        std::string Name;
        std::string Category = "General";
        UIPropKind Kind = UIPropKind::String;
        std::function<std::string(const UIElement&)> GetString;
        std::function<bool(UIElement&, std::string_view)> SetString;
    };

    struct UIWidgetTypeInfo
    {
        std::string TagName;       // e.g. "Button", "VStack", "Grid"
        std::string BaseTagName;   // e.g. "Element"
        std::function<Ref<UIElement>()> Factory;
        std::vector<UIPropertyDesc> Properties;
    };

    // Global widget factory & property reflection registry.
    // Powers .nui XML loading/saving, .nuib binary cooking, live UI Inspector, and NoxUIEditor.
    class UIRegistry
    {
    public:
        static UIRegistry& Get();

        // Registers all built-in NoxUI layouts and widgets (idempotent; called automatically on first use).
        void EnsureBuiltinsRegistered();

        void RegisterType(UIWidgetTypeInfo info);

        template <typename T>
        void Register(std::string tagName, std::string baseTag = "Element", std::vector<UIPropertyDesc> props = {})
        {
            UIWidgetTypeInfo info{};
            info.TagName = std::move(tagName);
            info.BaseTagName = std::move(baseTag);
            info.Factory = []() -> Ref<UIElement> { return CreateRef<T>(); };
            info.Properties = std::move(props);
            RegisterType(std::move(info));
        }

        Ref<UIElement> Create(std::string_view tagName) const;
        const UIWidgetTypeInfo* FindType(std::string_view tagName) const;
        // Finds the registered tag name for a runtime element instance (falls back to "Element").
        std::string_view GetTagName(const UIElement& element) const;

        // Collects all properties for `tagName`, walking BaseTagName inheritance chain (base first, derived overrides).
        std::vector<UIPropertyDesc> GetAllProperties(std::string_view tagName) const;

        bool SetProperty(UIElement& element, std::string_view propName, std::string_view value) const;
        bool GetProperty(const UIElement& element, std::string_view propName, std::string& outValue) const;

        std::vector<std::string> GetRegisteredTags() const;

    private:
        UIRegistry() = default;

        struct StringHash
        {
            using is_transparent = void;
            size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
            size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
            size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
        };

        bool m_BuiltinsRegistered = false;
        std::unordered_map<std::string, UIWidgetTypeInfo, StringHash, std::equal_to<>> m_Types;
    };
}

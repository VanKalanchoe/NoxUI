#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // Fast zero-dependency .nui (XML) and .nuib (cooked binary) UI tree serializer/loader.
    namespace UIMarkup
    {
        // Parses a .nui XML string into a live retained UIElement tree using UIRegistry.
        Ref<UIElement> LoadXmlString(std::string_view xml, std::string* outError = nullptr);

        // Serializes a UIElement tree into formatted .nui XML (omitting default-valued properties).
        std::string SaveXmlString(const UIElement& root);

        Ref<UIElement> LoadXmlFile(const std::filesystem::path& path, std::string* outError = nullptr);
        bool SaveXmlFile(const UIElement& root, const std::filesystem::path& path);

        // Cooked binary format (.nuib): magic "NUIB", version 1, deduplicated string table + packed tree.
        bool CookToBinary(const UIElement& root, std::vector<uint8_t>& outBytes);
        Ref<UIElement> LoadBinary(const uint8_t* data, size_t size, std::string* outError = nullptr);
        bool CookFile(const std::filesystem::path& nuiPath, const std::filesystem::path& nuibPath, std::string* outError = nullptr);

        // Transparent dual-format loader: loads <stem>.nuib if present (shipping build), else <stem>.nui (dev/editor).
        Ref<UIElement> LoadUI(const std::filesystem::path& path, std::string* outError = nullptr);

        // Depth-first lookup of a named element inside a loaded UI tree.
        UIElement* FindByName(UIElement& root, std::string_view name);

        template <typename T>
        T* FindByName(UIElement& root, std::string_view name)
        {
            return dynamic_cast<T*>(FindByName(root, name));
        }
    }
}

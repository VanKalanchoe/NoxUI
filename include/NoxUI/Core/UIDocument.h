#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "NoxUI/Core/UIAnimation.h"
#include "NoxUI/Core/UIBinding.h"
#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // Applies one animated value to an element (the same mapping the UI Studio timeline uses).
    void ApplyAnimationValue(UIElement& element, UIAnimProp prop, float value);
    bool ParseAnimProp(std::string_view name, UIAnimProp& out);
    const char* EasingName(UIEasing easing);
    bool ParseEasing(std::string_view name, UIEasing& out);

    // Storyboard <-> JSON (also accepts YAML).
    std::string SaveStoryboardJson(const UIStoryboard& storyboard);
    bool LoadStoryboardJson(std::string_view text, UIStoryboard& out, std::string* outError = nullptr);

    // Everything the UI Studio authors for one screen:
    //   screen.nui         element tree with {Binding}, Command, ItemsRepeater   (or cooked screen.nuib)
    //   screen.anim.json   timeline storyboard (keyframes)
    //   screen.nstyle      CSS rules / theme tokens
    //   screen.data.json   design-time sample data (scalars + lists)
    // Only the .nui is required; missing sidecars are simply empty.
    struct UIDocument
    {
        Ref<UIElement> Root;
        UIStoryboard Storyboard;
        std::vector<UIStoryboard> Storyboards; // Additional named storyboards (multi-storyboard support)
        std::string Css;
        UIDataContext SampleData;

        static std::filesystem::path AnimPath(const std::filesystem::path& nuiPath);
        static std::filesystem::path CssPath(const std::filesystem::path& nuiPath);
        static std::filesystem::path DataPath(const std::filesystem::path& nuiPath);

        // Loads from disk: supports cooked v2 .nuib single-file bundles ("NUID"), v1/v2 .nuib trees ("NUIB"),
        // or authoring .nui XML + sidecars (.anim.json, .nstyle, .data.json).
        bool Load(const std::filesystem::path& nuiPath, std::string* outError = nullptr, bool preferCooked = false);

        // In-memory / VFS loader (zero disk I/O): auto-detects "NUID" v2 bundle, "NUIB" binary tree, or XML.
        bool LoadFromBytes(const uint8_t* data, size_t size, std::string* outError = nullptr);

        // In-memory authoring loader when XML and sidecars were fetched from a virtual filesystem.
        bool LoadFromXmlAndSidecars(std::string_view xml,
                                    std::string_view animJson = {},
                                    std::string_view css = {},
                                    std::string_view dataJson = {},
                                    std::string* outError = nullptr);

        bool Save(const std::filesystem::path& nuiPath) const;

        // Cooks the entire document (UI tree + VisualStateGroups + Triggers + Storyboards + CSS + optional SampleData)
        // into a single self-contained binary .nuib v2 bundle ("NUID").
        bool CookToBinary(std::vector<uint8_t>& outBytes, bool includeSampleData = true) const;
        static bool CookFile(const std::filesystem::path& nuiPath,
                             const std::filesystem::path& nuibPath,
                             std::string* outError = nullptr,
                             bool includeSampleData = true);

        UIStoryboard* FindStoryboard(std::string_view name);
        void PlayStoryboardByName(std::string_view name, bool restart = true);
        void StopStoryboardByName(std::string_view name);

        // Runtime playback of the authored storyboards on Root (call PlayStoryboard once, UpdateStoryboard each frame).
        void PlayStoryboard(bool restart = true);
        void UpdateStoryboard(float dt);
        void EvaluateStoryboardAt(float timeSeconds);
    };
}

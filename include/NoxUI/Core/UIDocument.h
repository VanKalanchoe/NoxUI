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

        bool Load(const std::filesystem::path& nuiPath, std::string* outError = nullptr);
        bool Save(const std::filesystem::path& nuiPath) const;

        UIStoryboard* FindStoryboard(std::string_view name);
        void PlayStoryboardByName(std::string_view name, bool restart = true);
        void StopStoryboardByName(std::string_view name);

        // Runtime playback of the authored storyboards on Root (call PlayStoryboard once, UpdateStoryboard each frame).
        void PlayStoryboard(bool restart = true);
        void UpdateStoryboard(float dt);
        void EvaluateStoryboardAt(float timeSeconds);
    };
}

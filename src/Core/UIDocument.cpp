#include "NoxUI/Core/UIDocument.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include <yaml-cpp/yaml.h>

#include "NoxUI/Core/UIMarkup.h"

namespace NoxUI
{
    namespace
    {
        constexpr UIAnimProp kAllProps[] = { UIAnimProp::Opacity, UIAnimProp::TranslateX, UIAnimProp::TranslateY,
                                             UIAnimProp::ScaleX, UIAnimProp::ScaleY, UIAnimProp::Width, UIAnimProp::Height,
                                             UIAnimProp::Rotation };
        constexpr UIEasing kAllEasings[] = { UIEasing::Linear, UIEasing::EaseInQuad, UIEasing::EaseOutQuad, UIEasing::EaseInOutQuad,
                                             UIEasing::EaseInCubic, UIEasing::EaseOutCubic, UIEasing::EaseInOutCubic, UIEasing::EaseOutBack,
                                             UIEasing::EaseOutExpo, UIEasing::EaseInOutBounce };

        std::string FormatNum(float v)
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.4g", static_cast<double>(v));
            return buf;
        }

        std::string EscapeJson(std::string_view s)
        {
            std::string out;
            for (char c : s)
            {
                if (c == '"' || c == '\\') out.push_back('\\');
                out.push_back(c);
            }
            return out;
        }

        bool ReadTextFile(const std::filesystem::path& p, std::string& out)
        {
            std::ifstream in(p, std::ios::binary);
            if (!in)
                return false;
            std::ostringstream ss;
            ss << in.rdbuf();
            out = ss.str();
            return true;
        }

        bool WriteTextFile(const std::filesystem::path& p, std::string_view text)
        {
            std::ofstream out(p, std::ios::binary | std::ios::trunc);
            if (!out)
                return false;
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            return static_cast<bool>(out);
        }

        std::filesystem::path WithSuffix(const std::filesystem::path& nuiPath, const char* suffix)
        {
            std::filesystem::path p = nuiPath;
            p.replace_extension();
            p += suffix;
            return p;
        }
    }

    void ApplyAnimationValue(UIElement& el, UIAnimProp prop, float val)
    {
        switch (prop)
        {
        case UIAnimProp::Opacity:    el.Opacity = std::clamp(val, 0.0f, 1.0f); break;
        case UIAnimProp::TranslateX: el.RenderTransform.Translate.x = val; break;
        case UIAnimProp::TranslateY: el.RenderTransform.Translate.y = val; break;
        case UIAnimProp::ScaleX:     el.RenderTransform.Scale.x = std::max(0.01f, val); break;
        case UIAnimProp::ScaleY:     el.RenderTransform.Scale.y = std::max(0.01f, val); break;
        case UIAnimProp::Width:      el.WidthMode = UISizeMode::Fixed; el.FixedSize.x = std::max(4.0f, val); break;
        case UIAnimProp::Height:     el.HeightMode = UISizeMode::Fixed; el.FixedSize.y = std::max(4.0f, val); break;
        case UIAnimProp::Rotation:   el.RenderTransform.Rotation = val; break;
        }
    }

    bool ParseAnimProp(std::string_view name, UIAnimProp& out)
    {
        for (UIAnimProp p : kAllProps)
            if (name == UIAnimPropName(p)) { out = p; return true; }
        return false;
    }

    const char* EasingName(UIEasing e)
    {
        return UIEasingName(e);
    }

    bool ParseEasing(std::string_view name, UIEasing& out)
    {
        for (UIEasing e : kAllEasings)
            if (name == EasingName(e)) { out = e; return true; }
        return false;
    }

    std::string SaveStoryboardJson(const UIStoryboard& sb)
    {
        std::string out = "{\n";
        out += "  \"Name\": \"" + EscapeJson(sb.Name) + "\",\n";
        out += "  \"Duration\": " + FormatNum(sb.Duration) + ",\n";
        out += std::string("  \"Loop\": ") + (sb.Loop ? "true" : "false") + ",\n";
        out += std::string("  \"AutoReverse\": ") + (sb.AutoReverse ? "true" : "false") + ",\n";
        out += "  \"Tracks\": [";
        for (size_t t = 0; t < sb.Tracks.size(); ++t)
        {
            const UIAnimationTrack& tr = sb.Tracks[t];
            out += t == 0 ? "\n" : ",\n";
            out += "    { \"Target\": \"" + EscapeJson(tr.TargetName) + "\", \"Property\": \"" + UIAnimPropName(tr.Property) + "\", \"Keys\": [";
            for (size_t k = 0; k < tr.Keyframes.size(); ++k)
            {
                const UIKeyframe& kf = tr.Keyframes[k];
                if (k) out += ", ";
                out += "{ \"t\": " + FormatNum(kf.Time) + ", \"v\": " + FormatNum(kf.Value) + ", \"ease\": \"" + EasingName(kf.Easing) + "\" }";
            }
            out += "] }";
        }
        out += sb.Tracks.empty() ? "]\n" : "\n  ]\n";
        out += "}\n";
        return out;
    }

    bool LoadStoryboardJson(std::string_view text, UIStoryboard& out, std::string* outError)
    {
        try
        {
            const YAML::Node root = YAML::Load(std::string(text));
            if (!root || !root.IsMap())
            {
                if (outError) *outError = "Storyboard root must be an object";
                return false;
            }
            UIStoryboard sb;
            if (root["Name"]) sb.Name = root["Name"].as<std::string>();
            if (root["Duration"]) sb.Duration = std::max(0.1f, root["Duration"].as<float>());
            if (root["Loop"]) sb.Loop = root["Loop"].as<bool>();
            if (root["AutoReverse"]) sb.AutoReverse = root["AutoReverse"].as<bool>();
            if (const YAML::Node tracks = root["Tracks"]; tracks && tracks.IsSequence())
            {
                for (const YAML::Node& tn : tracks)
                {
                    UIAnimationTrack tr;
                    if (tn["Target"]) tr.TargetName = tn["Target"].as<std::string>();
                    if (!tn["Property"] || !ParseAnimProp(tn["Property"].as<std::string>(), tr.Property))
                        continue;
                    const YAML::Node keys = tn["Keys"] ? tn["Keys"] : tn["Keyframes"];
                    if (keys && keys.IsSequence())
                    {
                        for (const YAML::Node& kn : keys)
                        {
                            UIEasing ease = UIEasing::EaseOutCubic;
                            const YAML::Node en = kn["ease"] ? kn["ease"] : kn["Easing"];
                            if (en) ParseEasing(en.as<std::string>(), ease);
                            const YAML::Node tNode = kn["t"] ? kn["t"] : kn["Time"];
                            const YAML::Node vNode = kn["v"] ? kn["v"] : kn["Value"];
                            tr.SetKeyframe(tNode ? tNode.as<float>() : 0.0f, vNode ? vNode.as<float>() : 0.0f, ease);
                        }
                    }
                    sb.Tracks.push_back(std::move(tr));
                }
            }
            out = std::move(sb);
            return true;
        }
        catch (const std::exception& e)
        {
            if (outError) *outError = e.what();
            return false;
        }
    }

    std::filesystem::path UIDocument::AnimPath(const std::filesystem::path& nuiPath) { return WithSuffix(nuiPath, ".anim.json"); }
    std::filesystem::path UIDocument::CssPath(const std::filesystem::path& nuiPath) { return WithSuffix(nuiPath, ".nstyle"); }
    std::filesystem::path UIDocument::DataPath(const std::filesystem::path& nuiPath) { return WithSuffix(nuiPath, ".data.json"); }

    bool UIDocument::Load(const std::filesystem::path& nuiPath, std::string* outError)
    {
        Ref<UIElement> root = UIMarkup::LoadUI(nuiPath, outError);
        if (!root)
            return false;
        Root = root;
        Storyboard = {};
        Storyboards.clear();
        Css.clear();
        SampleData.Clear();

        std::string text;
        if (ReadTextFile(AnimPath(nuiPath), text))
        {
            LoadStoryboardJson(text, Storyboard, nullptr);
            try
            {
                const YAML::Node animRoot = YAML::Load(text);
                if (const YAML::Node extras = animRoot["ExtraStoryboards"]; extras && extras.IsSequence())
                {
                    for (const YAML::Node& sn : extras)
                    {
                        YAML::Emitter em;
                        em << sn;
                        UIStoryboard extraSb;
                        if (LoadStoryboardJson(em.c_str(), extraSb, nullptr))
                            Storyboards.push_back(std::move(extraSb));
                    }
                }
            }
            catch (...) {}
        }
        ReadTextFile(CssPath(nuiPath), Css);
        std::error_code ec;
        if (std::filesystem::exists(DataPath(nuiPath), ec))
            SampleData.LoadFromFile(DataPath(nuiPath), nullptr);
        return true;
    }

    bool UIDocument::Save(const std::filesystem::path& nuiPath) const
    {
        if (!Root || !UIMarkup::SaveXmlFile(*Root, nuiPath))
            return false;
        std::error_code ec;
        bool ok = true;
        if (!Storyboard.Tracks.empty() || !Storyboards.empty())
        {
            std::string json = SaveStoryboardJson(Storyboard);
            if (!Storyboards.empty())
            {
                const size_t closeBrace = json.rfind('}');
                if (closeBrace != std::string::npos)
                {
                    std::string extra = ",\n  \"ExtraStoryboards\": [\n";
                    for (size_t i = 0; i < Storyboards.size(); ++i)
                    {
                        if (i > 0) extra += ",\n";
                        extra += SaveStoryboardJson(Storyboards[i]);
                    }
                    extra += "  ]\n}\n";
                    // trim trailing whitespace before final '}'
                    size_t cut = closeBrace;
                    while (cut > 0 && (json[cut - 1] == '\n' || json[cut - 1] == '\r' || json[cut - 1] == ' '))
                        --cut;
                    json = json.substr(0, cut) + extra;
                }
            }
            ok &= WriteTextFile(AnimPath(nuiPath), json);
        }
        else
            std::filesystem::remove(AnimPath(nuiPath), ec);
        if (!Css.empty())
            ok &= WriteTextFile(CssPath(nuiPath), Css);
        if (!SampleData.GetValues().empty() || !SampleData.GetAllItems().empty())
            ok &= SampleData.SaveToFile(DataPath(nuiPath));
        return ok;
    }

    UIStoryboard* UIDocument::FindStoryboard(std::string_view name)
    {
        if (name.empty() || Storyboard.Name == name)
            return &Storyboard;
        for (UIStoryboard& sb : Storyboards)
            if (sb.Name == name)
                return &sb;
        return nullptr;
    }

    void UIDocument::PlayStoryboardByName(std::string_view name, bool restart)
    {
        if (UIStoryboard* sb = FindStoryboard(name))
        {
            if (restart)
            {
                sb->CurrentTime = 0.0f;
                sb->Reversing = false;
            }
            sb->Play();
        }
    }

    void UIDocument::StopStoryboardByName(std::string_view name)
    {
        if (UIStoryboard* sb = FindStoryboard(name))
            sb->Stop();
    }

    void UIDocument::PlayStoryboard(bool restart)
    {
        if (restart)
        {
            Storyboard.CurrentTime = 0.0f;
            Storyboard.Reversing = false;
        }
        Storyboard.Play();
        EvaluateStoryboardAt(Storyboard.CurrentTime);
    }

    void UIDocument::UpdateStoryboard(float dt)
    {
        if (!Root)
            return;
        auto applyFn = [this](const std::string& target, UIAnimProp prop, float v)
        {
            if (UIElement* el = UIDataContext::FindByName(Root.get(), target))
                ApplyAnimationValue(*el, prop, v);
        };
        Storyboard.Update(dt, applyFn);
        for (UIStoryboard& sb : Storyboards)
            sb.Update(dt, applyFn);
    }

    void UIDocument::EvaluateStoryboardAt(float timeSeconds)
    {
        if (!Root)
            return;
        Storyboard.Evaluate(timeSeconds, [this](const std::string& target, UIAnimProp prop, float v)
        {
            if (UIElement* el = UIDataContext::FindByName(Root.get(), target))
                ApplyAnimationValue(*el, prop, v);
        });
    }
}

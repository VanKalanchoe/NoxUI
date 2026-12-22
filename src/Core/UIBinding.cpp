#include "NoxUI/Core/UIBinding.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <sstream>

#include <yaml-cpp/yaml.h>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIMarkup.h"
#include "NoxUI/Widgets/UIButton.h"
#include "NoxUI/Widgets/UICheckBox.h"
#include "NoxUI/Widgets/UIDropdown.h"
#include "NoxUI/Widgets/UIIconButton.h"
#include "NoxUI/Widgets/UIItemsRepeater.h"
#include "NoxUI/Widgets/UISlider.h"
#include "NoxUI/Widgets/UITextInput.h"
#include "NoxUI/Widgets/UIToggleSwitch.h"

namespace NoxUI
{
    namespace
    {
        uint64_t Fnv1aMix(uint64_t h, std::string_view s)
        {
            for (unsigned char c : s)
            {
                h ^= static_cast<uint64_t>(c);
                h *= 1099511628211ull;
            }
            h ^= 0xFFull;
            h *= 1099511628211ull;
            return h;
        }

        uint64_t HashItemsPayload(
            std::string_view key,
            std::string_view tpl,
            const std::vector<UIDataContext::DataRow>& rows,
            uint64_t commandRev)
        {
            uint64_t h = 14695981039346656037ull;
            h = Fnv1aMix(h, key);
            h = Fnv1aMix(h, tpl);
            h ^= commandRev;
            h *= 1099511628211ull;
            h ^= static_cast<uint64_t>(rows.size());
            h *= 1099511628211ull;
            for (const auto& row : rows)
            {
                std::vector<std::pair<std::string_view, std::string_view>> sorted;
                sorted.reserve(row.size());
                for (const auto& [k, v] : row)
                    sorted.emplace_back(k, v);
                std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& [k, v] : sorted)
                {
                    h = Fnv1aMix(h, k);
                    h = Fnv1aMix(h, v);
                }
                h ^= 0xFEull;
                h *= 1099511628211ull;
            }
            return h == 0 ? 1ull : h;
        }

        std::string EscapeJson(std::string_view s)
        {
            std::string out;
            out.reserve(s.size() + 4);
            for (char c : s)
            {
                switch (c)
                {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:   out.push_back(c); break;
                }
            }
            return out;
        }

        void IngestYamlNode(
            const YAML::Node& node,
            const std::string& prefix,
            UIDataContext& ctx)
        {
            if (!node || node.IsNull())
                return;

            if (node.IsScalar())
            {
                if (!prefix.empty())
                    ctx.Set(prefix, node.as<std::string>());
                return;
            }

            if (node.IsSequence())
            {
                if (prefix.empty())
                    return;
                std::vector<UIDataContext::DataRow> rows;
                rows.reserve(node.size());
                size_t idx = 0;
                for (const YAML::Node& elem : node)
                {
                    UIDataContext::DataRow row;
                    row["Index"] = std::to_string(idx);
                    if (elem.IsMap())
                    {
                        for (auto it = elem.begin(); it != elem.end(); ++it)
                        {
                            const std::string k = it->first.as<std::string>();
                            if (it->second.IsScalar())
                                row[k] = it->second.as<std::string>();
                        }
                    }
                    else if (elem.IsScalar())
                    {
                        row["Value"] = elem.as<std::string>();
                    }
                    rows.push_back(std::move(row));
                    ++idx;
                }
                ctx.SetItems(prefix, std::move(rows));
                return;
            }

            if (node.IsMap())
            {
                for (auto it = node.begin(); it != node.end(); ++it)
                {
                    const std::string k = it->first.as<std::string>();
                    const std::string nextKey = prefix.empty() ? k : (prefix + "." + k);
                    IngestYamlNode(it->second, nextKey, ctx);
                }
            }
        }
    }

    bool UIDataContext::LoadFromString(std::string_view jsonOrYaml, std::string* outError)
    {
        try
        {
            const YAML::Node root = YAML::Load(std::string(jsonOrYaml));
            if (!root || root.IsNull())
                return true;
            if (!root.IsMap())
            {
                if (outError)
                    *outError = "Data root must be a JSON/YAML object";
                return false;
            }
            IngestYamlNode(root, {}, *this);
            return true;
        }
        catch (const std::exception& e)
        {
            if (outError)
                *outError = e.what();
            return false;
        }
    }

    bool UIDataContext::LoadFromFile(const std::filesystem::path& path, std::string* outError)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
        {
            if (outError)
                *outError = "Failed to open data file: " + path.string();
            return false;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        return LoadFromString(ss.str(), outError);
    }

    std::string UIDataContext::SaveToJsonString() const
    {
        std::vector<std::string> scalarKeys;
        scalarKeys.reserve(m_Values.size());
        for (const auto& [k, _] : m_Values)
            scalarKeys.push_back(k);
        std::sort(scalarKeys.begin(), scalarKeys.end());

        std::vector<std::string> itemKeys;
        itemKeys.reserve(m_Items.size());
        for (const auto& [k, _] : m_Items)
            itemKeys.push_back(k);
        std::sort(itemKeys.begin(), itemKeys.end());

        std::string out = "{\n";
        const size_t totalEntries = scalarKeys.size() + itemKeys.size();
        size_t written = 0;

        for (const std::string& k : scalarKeys)
        {
            ++written;
            out += "  \"" + EscapeJson(k) + "\": \"" + EscapeJson(m_Values.at(k)) + "\"";
            out += (written < totalEntries) ? ",\n" : "\n";
        }

        for (const std::string& k : itemKeys)
        {
            ++written;
            const auto& rows = m_Items.at(k);
            out += "  \"" + EscapeJson(k) + "\": [";
            if (!rows.empty())
                out += "\n";
            for (size_t r = 0; r < rows.size(); ++r)
            {
                const auto& row = rows[r];
                std::vector<std::string> rkeys;
                rkeys.reserve(row.size());
                for (const auto& [rk, _] : row)
                    rkeys.push_back(rk);
                std::sort(rkeys.begin(), rkeys.end());

                out += "    { ";
                for (size_t i = 0; i < rkeys.size(); ++i)
                {
                    out += "\"" + EscapeJson(rkeys[i]) + "\": \"" + EscapeJson(row.at(rkeys[i])) + "\"";
                    if (i + 1 < rkeys.size())
                        out += ", ";
                }
                out += " }";
                out += (r + 1 < rows.size()) ? ",\n" : "\n  ";
            }
            out += "]";
            out += (written < totalEntries) ? ",\n" : "\n";
        }

        out += "}\n";
        return out;
    }

    bool UIDataContext::SaveToFile(const std::filesystem::path& path) const
    {
        if (path.has_parent_path())
        {
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        const std::string json = SaveToJsonString();
        out.write(json.data(), static_cast<std::streamsize>(json.size()));
        return static_cast<bool>(out);
    }

    void UIDataContext::ApplyToTree(UIElement* root) const
    {
        if (!root)
            return;

        const UIRegistry& reg = UIRegistry::Get();
        const std::weak_ptr<CommandMap> weakCommands = m_Commands;

        auto lookup = [this](const std::string& key, const DataRow* rowOverride) -> const std::string*
        {
            if (rowOverride)
            {
                if (auto it = rowOverride->find(key); it != rowOverride->end())
                    return &it->second;
            }
            if (auto it = m_Values.find(key); it != m_Values.end())
                return &it->second;
            return nullptr;
        };

        std::function<void(UIElement*, const DataRow*)> applyNode = [&](UIElement* node, const DataRow* rowOverride)
        {
            if (!node)
                return;

            // 1. Apply declarative XML {Binding Key} attributes.
            for (const auto& [propName, dataKey] : node->PropertyBindings)
            {
                if (const std::string* val = lookup(dataKey, rowOverride))
                    reg.SetProperty(*node, propName, *val);
            }

            // 2. Wire declarative Command="ActionName" CommandParameter="..."
            if (!node->Command.empty() && !weakCommands.expired())
            {
                const std::string cmdName = node->Command;
                const std::string cmdParam = node->CommandParameter;
                auto fireWith = [weakCommands, cmdName](const std::string& cmdParam)
                {
                    // Run at the start of the next frame: a handler may re-apply the data context, which rewires this very
                    // callback or rebuilds the ItemsRepeater row that holds the clicked button.
                    auto run = [weakCommands, cmdName, cmdParam]()
                    {
                        if (auto cmds = weakCommands.lock())
                        {
                            if (auto it = cmds->find(cmdName); it != cmds->end() && it->second)
                                it->second(cmdParam);
                        }
                    };
                    if (UIContext* ctx = UIContext::GetCurrent())
                        ctx->Defer(std::move(run));
                    else
                        run();
                };
                auto fire = [fireWith, cmdParam]() { fireWith(cmdParam); };
                // A widget with a value gives the command its new value; with a CommandParameter "parameter=value", so that one command
                // serves many of them.
                auto fireValue = [fireWith, cmdParam](const std::string& value) { fireWith(cmdParam.empty() ? value : cmdParam + "=" + value); };

                if (auto* slider = dynamic_cast<UISlider*>(node))
                {
                    slider->OnChanged = [fireValue](float value) { fireValue(std::format("{}", value)); }; // ('.' in every language)
                }
                else if (auto* check = dynamic_cast<UICheckBox*>(node))
                {
                    check->OnChanged = [fireValue](bool on) { fireValue(on ? "true" : "false"); };
                }
                else if (auto* toggle = dynamic_cast<UIToggleSwitch*>(node))
                {
                    toggle->OnToggled = [fireValue](bool on) { fireValue(on ? "true" : "false"); };
                }
                else if (auto* input = dynamic_cast<UITextInput*>(node))
                {
                    input->OnChanged = [fireValue](const std::string& text) { fireValue(text); };
                }
                else if (auto* dropdown = dynamic_cast<UIDropdown*>(node))
                {
                    dropdown->OnSelectionChanged = [fireValue](int index) { fireValue(std::to_string(index)); };
                }
                else if (auto* btn = dynamic_cast<UIButton*>(node))
                {
                    btn->OnClick = fire;
                }
                else if (auto* ibtn = dynamic_cast<UIIconButton*>(node))
                {
                    ibtn->OnClick = fire;
                }
                else
                {
                    node->Interactive = true;
                    node->HitTestMode = UIHitTestMode::Self;
                    node->OnMouseUp = [fire](const UIPointerEvent& e) -> bool
                    {
                        if (e.Button != 1) // (left)
                            return false;
                        fire();
                        return true;
                    };
                }
            }

            // 3. Populate data-driven UIItemsRepeater from m_Items.
            if (auto* rep = dynamic_cast<UIItemsRepeater*>(node))
            {
                std::string sourceKey = rep->ItemsSource;
                if (sourceKey.empty())
                {
                    for (const auto& [propName, dataKey] : rep->PropertyBindings)
                    {
                        if (propName == "ItemsSource")
                        {
                            sourceKey = dataKey;
                            break;
                        }
                    }
                }
                if (!sourceKey.empty() && !rep->ItemTemplateXml.empty())
                {
                    if (const std::vector<DataRow>* rows = GetItems(sourceKey))
                    {
                        const uint64_t hash = HashItemsPayload(sourceKey, rep->ItemTemplateXml, *rows, m_CommandRevision);
                        if (hash != rep->GetLastAppliedHash() || rep->GetChildren().size() != rows->size())
                        {
                            rep->ClearChildren();
                            for (size_t rowIdx = 0; rowIdx < rows->size(); ++rowIdx)
                            {
                                const DataRow& row = (*rows)[rowIdx];
                                if (Ref<UIElement> item = UIMarkup::LoadXmlString(rep->ItemTemplateXml))
                                {
                                    applyNode(item.get(), &row);
                                    if (rep->Selectable)
                                    {
                                        item->Interactive = true;
                                        item->HitTestMode = UIHitTestMode::Self;
                                        auto prevUp = item->OnMouseUp;
                                        std::weak_ptr<bool> aliveWeak = m_Alive;
                                        auto* selfCtx = const_cast<UIDataContext*>(this);
                                        WeakRef<UIElement> weakRoot(root);
                                        WeakRef<UIItemsRepeater> weakRep(rep);
                                        const std::string prefix = rep->SelectedPrefix;
                                        const std::string selCmd = rep->SelectionCommand;
                                        const DataRow rowCopy = row;
                                        item->OnMouseUp = [prevUp, aliveWeak, selfCtx, weakRoot, weakRep, prefix, selCmd, rowCopy, rowIdx](const UIPointerEvent& e) -> bool
                                        {
                                            if (e.Button != 1)
                                                return prevUp ? prevUp(e) : false;
                                            auto run = [aliveWeak, selfCtx, weakRoot, weakRep, prefix, selCmd, rowCopy, rowIdx]()
                                            {
                                                auto alive = aliveWeak.lock();
                                                if (!alive || !*alive)
                                                    return;
                                                Ref<UIItemsRepeater> r = weakRep.Lock();
                                                Ref<UIElement> rt = weakRoot.Lock();
                                                if (r)
                                                {
                                                    r->SelectedIndex = static_cast<int>(rowIdx);
                                                    for (size_t i = 0; i < r->GetChildren().size(); ++i)
                                                        GoToVisualState(*r->GetChildren()[i], i == rowIdx ? "Selected" : "Normal");
                                                }
                                                if (!prefix.empty())
                                                {
                                                    selfCtx->Set(prefix + ".Index", std::to_string(rowIdx));
                                                    for (const auto& [rk, rv] : rowCopy)
                                                        selfCtx->Set(prefix + "." + rk, rv);
                                                }
                                                if (!selCmd.empty())
                                                {
                                                    std::string param = std::to_string(rowIdx);
                                                    if (auto it = rowCopy.find("Name"); it != rowCopy.end())
                                                        param = it->second;
                                                    selfCtx->ExecuteCommand(selCmd, param);
                                                }
                                                if (rt)
                                                    selfCtx->ApplyToTree(rt.get());
                                            };
                                            if (UIContext* ctx = UIContext::GetCurrent())
                                                ctx->Defer(std::move(run));
                                            else
                                                run();
                                            if (prevUp) prevUp(e);
                                            return true;
                                        };
                                    }
                                    rep->AddChild(item);
                                }
                            }
                            if (rep->Selectable && rep->SelectedIndex >= 0 && static_cast<size_t>(rep->SelectedIndex) < rep->GetChildren().size())
                                GoToVisualState(*rep->GetChildren()[static_cast<size_t>(rep->SelectedIndex)], "Selected");
                            rep->SetLastAppliedHash(hash);
                        }
                        return;
                    }
                }
            }

            // 3b. Evaluate declarative DataEquals triggers against current DataContext values.
            for (const UITrigger& tr : node->Triggers)
            {
                if (tr.Event == UITriggerEvent::DataEquals && !tr.BindingKey.empty())
                {
                    if (const std::string* cur = lookup(tr.BindingKey, rowOverride); cur && *cur == tr.CompareValue)
                        ExecuteTriggerActions(*node, tr.Actions);
                }
            }

            for (const auto& ch : node->GetChildren())
                applyNode(ch.get(), rowOverride);
        };

        applyNode(root, nullptr);

        // 4. Apply imperative registered bindings.
        for (const UIPropertyBinding& b : m_Bindings)
        {
            auto it = m_Values.find(b.DataKey);
            if (it == m_Values.end())
                continue;
            if (UIElement* target = FindByName(root, b.ElementName))
                reg.SetProperty(*target, b.PropertyName, it->second);
        }
    }
}

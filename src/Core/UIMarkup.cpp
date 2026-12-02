#include "NoxUI/Core/UIMarkup.h"

#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_map>

#include "NoxUI/Core/UIReflection.h"
#include "NoxUI/Widgets/UIItemsRepeater.h"

namespace NoxUI::UIMarkup
{
    namespace
    {
        // Declarative XAML/Noesis-style data binding: Attr="{Binding DataKey}" -> recorded on the element, not set as a value.
        bool TryRecordBinding(UIElement& elem, std::string_view attrName, std::string_view attrVal)
        {
            std::string_view sv = attrVal;
            while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
            while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
            if (sv.size() <= 10 || sv.front() != '{' || sv.back() != '}' || sv.substr(1, 7) != "Binding")
                return false;
            std::string_view key = sv.substr(8, sv.size() - 9);
            while (!key.empty() && std::isspace(static_cast<unsigned char>(key.front()))) key.remove_prefix(1);
            while (!key.empty() && std::isspace(static_cast<unsigned char>(key.back()))) key.remove_suffix(1);
            if (key.empty())
                return false;
            elem.PropertyBindings.emplace_back(std::string(attrName), std::string(key));
            return true;
        }
        // ---------------------------------------------------------------------
        // Lightweight recursive-descent XML parser for .nui markup
        // ---------------------------------------------------------------------
        struct XmlParser
        {
            std::string_view Src;
            size_t Pos = 0;
            std::string Error;

            bool Eof() const { return Pos >= Src.size(); }
            char Peek() const { return Pos < Src.size() ? Src[Pos] : '\0'; }

            void SkipWS()
            {
                while (!Eof() && std::isspace(static_cast<unsigned char>(Src[Pos])))
                    ++Pos;
            }

            void SkipMisc()
            {
                for (;;)
                {
                    SkipWS();
                    if (Src.substr(Pos, 4) == "<!--")
                    {
                        const size_t end = Src.find("-->", Pos + 4);
                        Pos = (end == std::string_view::npos) ? Src.size() : end + 3;
                        continue;
                    }
                    if (Src.substr(Pos, 2) == "<?")
                    {
                        const size_t end = Src.find("?>", Pos + 2);
                        Pos = (end == std::string_view::npos) ? Src.size() : end + 2;
                        continue;
                    }
                    break;
                }
            }

            std::string_view ReadName()
            {
                const size_t start = Pos;
                while (!Eof())
                {
                    const unsigned char c = static_cast<unsigned char>(Src[Pos]);
                    if (std::isalnum(c) || c == '_' || c == '-' || c == '.' || c == ':')
                        ++Pos;
                    else
                        break;
                }
                return Src.substr(start, Pos - start);
            }

            static std::string UnescapeXml(std::string_view sv)
            {
                std::string out;
                out.reserve(sv.size());
                for (size_t i = 0; i < sv.size(); ++i)
                {
                    if (sv[i] == '&')
                    {
                        if (sv.substr(i, 4) == "&lt;") { out.push_back('<'); i += 3; continue; }
                        if (sv.substr(i, 4) == "&gt;") { out.push_back('>'); i += 3; continue; }
                        if (sv.substr(i, 5) == "&amp;") { out.push_back('&'); i += 4; continue; }
                        if (sv.substr(i, 6) == "&quot;") { out.push_back('"'); i += 5; continue; }
                        if (sv.substr(i, 6) == "&apos;") { out.push_back('\''); i += 5; continue; }
                    }
                    out.push_back(sv[i]);
                }
                return out;
            }

            bool ReadQuotedValue(std::string& out)
            {
                SkipWS();
                if (Eof() || (Peek() != '"' && Peek() != '\''))
                {
                    Error = "Expected quoted attribute value";
                    return false;
                }
                const char quote = Src[Pos++];
                const size_t start = Pos;
                while (!Eof() && Src[Pos] != quote)
                    ++Pos;
                if (Eof())
                {
                    Error = "Unterminated attribute string";
                    return false;
                }
                out = UnescapeXml(Src.substr(start, Pos - start));
                ++Pos; // consume closing quote
                return true;
            }

            bool ParseAttrs(std::unordered_map<std::string, std::string>& outAttrs, bool& outSelfClosing)
            {
                outSelfClosing = false;
                for (;;)
                {
                    SkipWS();
                    if (Eof()) { Error = "Unexpected EOF in tag attributes"; return false; }
                    if (Src.substr(Pos, 2) == "/>") { Pos += 2; outSelfClosing = true; return true; }
                    if (Peek() == '>') { ++Pos; return true; }
                    const std::string_view k = ReadName();
                    if (k.empty()) { Error = "Invalid attribute name"; return false; }
                    SkipWS();
                    if (Eof() || Peek() != '=') { Error = "Expected '='"; return false; }
                    ++Pos;
                    std::string v;
                    if (!ReadQuotedValue(v)) return false;
                    outAttrs[std::string(k)] = std::move(v);
                }
            }

            bool ParseVisualStateGroup(UIElement& owner)
            {
                std::unordered_map<std::string, std::string> attrs;
                bool selfClose = false;
                if (!ParseAttrs(attrs, selfClose)) return false;
                UIVisualStateGroup grp;
                if (auto it = attrs.find("Name"); it != attrs.end()) grp.Name = it->second;
                if (auto it = attrs.find("ActiveState"); it != attrs.end()) grp.ActiveState = it->second;
                if (!selfClose)
                {
                    for (;;)
                    {
                        SkipMisc();
                        if (Eof()) { Error = "Unclosed <VisualStateGroup>"; return false; }
                        if (Src.substr(Pos, 2) == "</")
                        {
                            Pos += 2; ReadName(); SkipWS();
                            if (!Eof() && Peek() == '>') ++Pos;
                            break;
                        }
                        if (Peek() != '<') { ++Pos; continue; }
                        ++Pos;
                        const std::string_view childTag = ReadName();
                        std::unordered_map<std::string, std::string> stAttrs;
                        bool stSelfClose = false;
                        if (!ParseAttrs(stAttrs, stSelfClose)) return false;
                        if (childTag == "VisualState")
                        {
                            UIVisualState st;
                            if (auto it = stAttrs.find("Name"); it != stAttrs.end()) st.Name = it->second;
                            if (auto it = stAttrs.find("Storyboard"); it != stAttrs.end()) st.StoryboardName = it->second;
                            if (!stSelfClose)
                            {
                                for (;;)
                                {
                                    SkipMisc();
                                    if (Eof()) { Error = "Unclosed <VisualState>"; return false; }
                                    if (Src.substr(Pos, 2) == "</")
                                    {
                                        Pos += 2; ReadName(); SkipWS();
                                        if (!Eof() && Peek() == '>') ++Pos;
                                        break;
                                    }
                                    if (Peek() != '<') { ++Pos; continue; }
                                    ++Pos;
                                    const std::string_view setTag = ReadName();
                                    std::unordered_map<std::string, std::string> setAttrs;
                                    bool setSelfClose = false;
                                    if (!ParseAttrs(setAttrs, setSelfClose)) return false;
                                    if (setTag == "Setter")
                                    {
                                        UIStateSetter s;
                                        if (auto it = setAttrs.find("Target"); it != setAttrs.end()) s.TargetName = it->second;
                                        if (auto it = setAttrs.find("Property"); it != setAttrs.end()) s.Property = it->second;
                                        if (auto it = setAttrs.find("Value"); it != setAttrs.end()) s.Value = it->second;
                                        st.Setters.push_back(std::move(s));
                                    }
                                    if (!setSelfClose)
                                    {
                                        const size_t closePos = Src.find("</", Pos);
                                        if (closePos != std::string_view::npos)
                                        {
                                            Pos = closePos + 2; ReadName(); SkipWS();
                                            if (!Eof() && Peek() == '>') ++Pos;
                                        }
                                    }
                                }
                            }
                            grp.States.push_back(std::move(st));
                        }
                    }
                }
                owner.VisualStateGroups.push_back(std::move(grp));
                return true;
            }

            bool ParseTrigger(UIElement& owner)
            {
                std::unordered_map<std::string, std::string> attrs;
                bool selfClose = false;
                if (!ParseAttrs(attrs, selfClose)) return false;
                UITrigger tr;
                if (auto it = attrs.find("Event"); it != attrs.end()) ParseTriggerEvent(it->second, tr.Event);
                if (auto it = attrs.find("Binding"); it != attrs.end()) tr.BindingKey = it->second;
                if (auto it = attrs.find("Value"); it != attrs.end()) tr.CompareValue = it->second;
                if (!selfClose)
                {
                    for (;;)
                    {
                        SkipMisc();
                        if (Eof()) { Error = "Unclosed <Trigger>"; return false; }
                        if (Src.substr(Pos, 2) == "</")
                        {
                            Pos += 2; ReadName(); SkipWS();
                            if (!Eof() && Peek() == '>') ++Pos;
                            break;
                        }
                        if (Peek() != '<') { ++Pos; continue; }
                        ++Pos;
                        const std::string_view actTag = ReadName();
                        std::unordered_map<std::string, std::string> actAttrs;
                        bool actSelfClose = false;
                        if (!ParseAttrs(actAttrs, actSelfClose)) return false;
                        if (actTag == "Action")
                        {
                            UITriggerAction act;
                            if (auto it = actAttrs.find("Kind"); it != actAttrs.end()) ParseActionKind(it->second, act.Kind);
                            if (auto it = actAttrs.find("Target"); it != actAttrs.end()) act.TargetName = it->second;
                            if (auto it = actAttrs.find("Property"); it != actAttrs.end()) act.Property = it->second;
                            if (auto it = actAttrs.find("State"); it != actAttrs.end() && act.Property.empty()) act.Property = it->second;
                            if (auto it = actAttrs.find("Value"); it != actAttrs.end()) act.Value = it->second;
                            tr.Actions.push_back(std::move(act));
                        }
                        if (!actSelfClose)
                        {
                            const size_t closePos = Src.find("</", Pos);
                            if (closePos != std::string_view::npos)
                            {
                                Pos = closePos + 2; ReadName(); SkipWS();
                                if (!Eof() && Peek() == '>') ++Pos;
                            }
                        }
                    }
                }
                owner.Triggers.push_back(std::move(tr));
                return true;
            }

            Ref<UIElement> ParseElement()
            {
                SkipMisc();
                if (Eof() || Peek() != '<')
                {
                    Error = "Expected '<'";
                    return nullptr;
                }
                ++Pos; // '<'
                const std::string_view tag = ReadName();
                if (tag.empty())
                {
                    Error = "Empty tag name";
                    return nullptr;
                }

                UIRegistry& reg = UIRegistry::Get();
                Ref<UIElement> elem = reg.Create(tag);
                if (!elem)
                {
                    Error = "Unknown UI tag: " + std::string(tag);
                    return nullptr;
                }

                // Parse attributes
                for (;;)
                {
                    SkipWS();
                    if (Eof())
                    {
                        Error = "Unexpected EOF inside <" + std::string(tag) + ">";
                        return nullptr;
                    }
                    if (Src.substr(Pos, 2) == "/>")
                    {
                        Pos += 2;
                        return elem;
                    }
                    if (Peek() == '>')
                    {
                        ++Pos;
                        break;
                    }

                    const std::string_view attrName = ReadName();
                    if (attrName.empty())
                    {
                        Error = "Invalid attribute in <" + std::string(tag) + ">";
                        return nullptr;
                    }
                    SkipWS();
                    if (Eof() || Peek() != '=')
                    {
                        Error = "Expected '=' after attribute '" + std::string(attrName) + "'";
                        return nullptr;
                    }
                    ++Pos; // '='
                    std::string attrVal;
                    if (!ReadQuotedValue(attrVal))
                        return nullptr;

                    if (TryRecordBinding(*elem, attrName, attrVal))
                        continue;

                    reg.SetProperty(*elem, attrName, attrVal);
                }

                // Parse children until </tag>
                for (;;)
                {
                    SkipMisc();
                    if (Eof())
                    {
                        Error = "Unclosed tag <" + std::string(tag) + ">";
                        return nullptr;
                    }
                    if (Src.substr(Pos, 2) == "</")
                    {
                        Pos += 2;
                        const std::string_view closeTag = ReadName();
                        SkipWS();
                        if (Eof() || Peek() != '>')
                        {
                            Error = "Expected '>' in closing tag";
                            return nullptr;
                        }
                        ++Pos;
                        if (closeTag != tag)
                        {
                            Error = "Mismatched closing tag </" + std::string(closeTag) + "> for <" + std::string(tag) + ">";
                            return nullptr;
                        }
                        return elem;
                    }
                    if (Peek() == '<')
                    {
                        const size_t savedPos = Pos;
                        ++Pos;
                        const std::string_view nextTag = ReadName();
                        if (nextTag == "VisualStateGroup")
                        {
                            if (!ParseVisualStateGroup(*elem))
                                return nullptr;
                            continue;
                        }
                        if (nextTag == "Trigger")
                        {
                            if (!ParseTrigger(*elem))
                                return nullptr;
                            continue;
                        }
                        Pos = savedPos;
                        Ref<UIElement> child = ParseElement();
                        if (!child)
                            return nullptr;
                        elem->AddChild(child);
                    }
                    else
                    {
                        // Inner text content -> assign to "Text" property if present
                        const size_t start = Pos;
                        while (!Eof() && Src[Pos] != '<')
                            ++Pos;
                        std::string text = UnescapeXml(Src.substr(start, Pos - start));
                        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
                            text.erase(text.begin());
                        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
                            text.pop_back();
                        if (!text.empty())
                            reg.SetProperty(*elem, "Text", text);
                    }
                }
            }
        };

        std::string EscapeXml(std::string_view sv)
        {
            std::string out;
            out.reserve(sv.size());
            for (char c : sv)
            {
                switch (c)
                {
                case '<':  out += "&lt;"; break;
                case '>':  out += "&gt;"; break;
                case '&':  out += "&amp;"; break;
                case '"':  out += "&quot;"; break;
                default:   out.push_back(c); break;
                }
            }
            return out;
        }

        void CollectDiffProperties(const UIElement& elem, std::vector<std::pair<std::string, std::string>>& outProps)
        {
            const UIRegistry& reg = UIRegistry::Get();
            const std::string_view tag = reg.GetTagName(elem);
            const Ref<UIElement> def = reg.Create(tag);
            const auto props = reg.GetAllProperties(tag);

            for (const UIPropertyDesc& prop : props)
            {
                if (!prop.GetString)
                    continue;
                // Preserve declarative XML {Binding Key} expressions on save.
                auto bindIt = std::find_if(elem.PropertyBindings.begin(), elem.PropertyBindings.end(),
                    [&](const auto& kv) { return kv.first == prop.Name; });
                if (bindIt != elem.PropertyBindings.end())
                {
                    outProps.emplace_back(prop.Name, "{Binding " + bindIt->second + "}");
                    continue;
                }
                const std::string val = prop.GetString(elem);
                const std::string defVal = def ? prop.GetString(*def) : std::string();
                if (val != defVal)
                    outProps.emplace_back(prop.Name, val);
            }
        }

        void WriteXmlElement(const UIElement& elem, int indent, std::string& out)
        {
            const UIRegistry& reg = UIRegistry::Get();
            const std::string_view tag = reg.GetTagName(elem);
            out.append(static_cast<size_t>(indent) * 2, ' ');
            out.push_back('<');
            out.append(tag);

            std::vector<std::pair<std::string, std::string>> props;
            CollectDiffProperties(elem, props);
            for (const auto& [k, v] : props)
            {
                out.push_back(' ');
                out.append(k);
                out += "=\"";
                out.append(EscapeXml(v));
                out.push_back('"');
            }

            const bool hasChildren = (!elem.GetChildren().empty() && !dynamic_cast<const UIItemsRepeater*>(&elem));
            const bool hasInteractivity = !elem.VisualStateGroups.empty() || !elem.Triggers.empty();
            // (an ItemsRepeater's children are generated from its ItemTemplate and data: never saved)
            if (!hasChildren && !hasInteractivity)
            {
                out += " />\n";
                return;
            }
            out += ">\n";
            for (const UIVisualStateGroup& grp : elem.VisualStateGroups)
            {
                out.append(static_cast<size_t>(indent + 1) * 2, ' ');
                out += "<VisualStateGroup Name=\"" + EscapeXml(grp.Name) + "\">\n";
                for (const UIVisualState& st : grp.States)
                {
                    out.append(static_cast<size_t>(indent + 2) * 2, ' ');
                    out += "<VisualState Name=\"" + EscapeXml(st.Name) + "\"";
                    if (!st.StoryboardName.empty())
                        out += " Storyboard=\"" + EscapeXml(st.StoryboardName) + "\"";
                    if (st.Setters.empty())
                    {
                        out += " />\n";
                        continue;
                    }
                    out += ">\n";
                    for (const UIStateSetter& s : st.Setters)
                    {
                        out.append(static_cast<size_t>(indent + 3) * 2, ' ');
                        out += "<Setter";
                        if (!s.TargetName.empty()) out += " Target=\"" + EscapeXml(s.TargetName) + "\"";
                        out += " Property=\"" + EscapeXml(s.Property) + "\" Value=\"" + EscapeXml(s.Value) + "\" />\n";
                    }
                    out.append(static_cast<size_t>(indent + 2) * 2, ' ');
                    out += "</VisualState>\n";
                }
                out.append(static_cast<size_t>(indent + 1) * 2, ' ');
                out += "</VisualStateGroup>\n";
            }
            for (const UITrigger& tr : elem.Triggers)
            {
                out.append(static_cast<size_t>(indent + 1) * 2, ' ');
                out += std::string("<Trigger Event=\"") + TriggerEventName(tr.Event) + "\"";
                if (!tr.BindingKey.empty()) out += " Binding=\"" + EscapeXml(tr.BindingKey) + "\"";
                if (!tr.CompareValue.empty()) out += " Value=\"" + EscapeXml(tr.CompareValue) + "\"";
                if (tr.Actions.empty())
                {
                    out += " />\n";
                    continue;
                }
                out += ">\n";
                for (const UITriggerAction& act : tr.Actions)
                {
                    out.append(static_cast<size_t>(indent + 2) * 2, ' ');
                    out += std::string("<Action Kind=\"") + ActionKindName(act.Kind) + "\"";
                    if (!act.TargetName.empty()) out += " Target=\"" + EscapeXml(act.TargetName) + "\"";
                    if (!act.Property.empty()) out += " Property=\"" + EscapeXml(act.Property) + "\"";
                    if (!act.Value.empty()) out += " Value=\"" + EscapeXml(act.Value) + "\"";
                    out += " />\n";
                }
                out.append(static_cast<size_t>(indent + 1) * 2, ' ');
                out += "</Trigger>\n";
            }
            if (hasChildren)
            {
                for (const auto& child : elem.GetChildren())
                    WriteXmlElement(*child, indent + 1, out);
            }
            out.append(static_cast<size_t>(indent) * 2, ' ');
            out += "</";
            out.append(tag);
            out += ">\n";
        }

        // ---------------------------------------------------------------------
        // Cooked binary (.nuib) helpers
        // ---------------------------------------------------------------------
        constexpr uint32_t kNuibMagic = 0x4249554Eu; // "NUIB" little-endian
        constexpr uint32_t kNuibVersion = 2u;

        void WriteU32(std::vector<uint8_t>& buf, uint32_t v)
        {
            const size_t pos = buf.size();
            buf.resize(pos + 4);
            std::memcpy(buf.data() + pos, &v, 4);
        }

        bool ReadU32(const uint8_t* data, size_t size, size_t& cursor, uint32_t& out)
        {
            if (cursor + 4 > size)
                return false;
            std::memcpy(&out, data + cursor, 4);
            cursor += 4;
            return true;
        }

        struct BinaryCooker
        {
            std::vector<std::string> Strings;
            std::unordered_map<std::string, uint32_t> StringMap;
            std::vector<uint8_t> NodeStream;

            uint32_t Intern(const std::string& s)
            {
                auto it = StringMap.find(s);
                if (it != StringMap.end())
                    return it->second;
                const uint32_t id = static_cast<uint32_t>(Strings.size());
                Strings.push_back(s);
                StringMap[s] = id;
                return id;
            }

            void EmitNode(const UIElement& elem)
            {
                const UIRegistry& reg = UIRegistry::Get();
                const uint32_t tagId = Intern(std::string(reg.GetTagName(elem)));

                std::vector<std::pair<std::string, std::string>> props;
                CollectDiffProperties(elem, props);

                WriteU32(NodeStream, tagId);
                WriteU32(NodeStream, static_cast<uint32_t>(props.size()));
                for (const auto& [k, v] : props)
                {
                    WriteU32(NodeStream, Intern(k));
                    WriteU32(NodeStream, Intern(v));
                }

                // v2: VisualStateGroups
                WriteU32(NodeStream, static_cast<uint32_t>(elem.VisualStateGroups.size()));
                for (const UIVisualStateGroup& grp : elem.VisualStateGroups)
                {
                    WriteU32(NodeStream, Intern(grp.Name));
                    WriteU32(NodeStream, static_cast<uint32_t>(grp.States.size()));
                    for (const UIVisualState& st : grp.States)
                    {
                        WriteU32(NodeStream, Intern(st.Name));
                        WriteU32(NodeStream, Intern(st.StoryboardName));
                        WriteU32(NodeStream, static_cast<uint32_t>(st.Setters.size()));
                        for (const UIStateSetter& setter : st.Setters)
                        {
                            WriteU32(NodeStream, Intern(setter.TargetName));
                            WriteU32(NodeStream, Intern(setter.Property));
                            WriteU32(NodeStream, Intern(setter.Value));
                        }
                    }
                }

                // v2: Triggers
                WriteU32(NodeStream, static_cast<uint32_t>(elem.Triggers.size()));
                for (const UITrigger& tr : elem.Triggers)
                {
                    WriteU32(NodeStream, static_cast<uint32_t>(tr.Event));
                    WriteU32(NodeStream, Intern(tr.BindingKey));
                    WriteU32(NodeStream, Intern(tr.CompareValue));
                    WriteU32(NodeStream, static_cast<uint32_t>(tr.Actions.size()));
                    for (const UITriggerAction& act : tr.Actions)
                    {
                        WriteU32(NodeStream, static_cast<uint32_t>(act.Kind));
                        WriteU32(NodeStream, Intern(act.TargetName));
                        WriteU32(NodeStream, Intern(act.Property));
                        WriteU32(NodeStream, Intern(act.Value));
                    }
                }

                const bool generated = dynamic_cast<const UIItemsRepeater*>(&elem) != nullptr;
                WriteU32(NodeStream, generated ? 0u : static_cast<uint32_t>(elem.GetChildren().size()));
                if (!generated)
                    for (const auto& child : elem.GetChildren())
                        EmitNode(*child);
            }
        };

        Ref<UIElement> ReadBinaryNode(const uint8_t* data, size_t size, size_t& cursor, uint32_t version, const std::vector<std::string>& strings, std::string& err)
        {
            uint32_t tagId = 0, propCount = 0;
            if (!ReadU32(data, size, cursor, tagId) || !ReadU32(data, size, cursor, propCount) || tagId >= strings.size())
            {
                err = "Corrupt .nuib node header";
                return nullptr;
            }
            const UIRegistry& reg = UIRegistry::Get();
            Ref<UIElement> elem = reg.Create(strings[tagId]);
            if (!elem)
            {
                err = "Unknown UI tag in .nuib: " + strings[tagId];
                return nullptr;
            }
            for (uint32_t i = 0; i < propCount; ++i)
            {
                uint32_t kId = 0, vId = 0;
                if (!ReadU32(data, size, cursor, kId) || !ReadU32(data, size, cursor, vId) ||
                    kId >= strings.size() || vId >= strings.size())
                {
                    err = "Corrupt .nuib property entry";
                    return nullptr;
                }
                if (!TryRecordBinding(*elem, strings[kId], strings[vId]))
                    reg.SetProperty(*elem, strings[kId], strings[vId]);
            }

            if (version >= 2u)
            {
                uint32_t groupCount = 0;
                if (!ReadU32(data, size, cursor, groupCount))
                {
                    err = "Corrupt .nuib visual state group count";
                    return nullptr;
                }
                elem->VisualStateGroups.reserve(groupCount);
                for (uint32_t g = 0; g < groupCount; ++g)
                {
                    uint32_t gNameId = 0, stateCount = 0;
                    if (!ReadU32(data, size, cursor, gNameId) || !ReadU32(data, size, cursor, stateCount) ||
                        gNameId >= strings.size())
                    {
                        err = "Corrupt .nuib visual state group";
                        return nullptr;
                    }
                    UIVisualStateGroup grp;
                    grp.Name = strings[gNameId];
                    grp.States.reserve(stateCount);
                    for (uint32_t s = 0; s < stateCount; ++s)
                    {
                        uint32_t sNameId = 0, sbNameId = 0, setterCount = 0;
                        if (!ReadU32(data, size, cursor, sNameId) || !ReadU32(data, size, cursor, sbNameId) ||
                            !ReadU32(data, size, cursor, setterCount) ||
                            sNameId >= strings.size() || sbNameId >= strings.size())
                        {
                            err = "Corrupt .nuib visual state";
                            return nullptr;
                        }
                        UIVisualState st;
                        st.Name = strings[sNameId];
                        st.StoryboardName = strings[sbNameId];
                        st.Setters.reserve(setterCount);
                        for (uint32_t k = 0; k < setterCount; ++k)
                        {
                            uint32_t tId = 0, pId = 0, vId = 0;
                            if (!ReadU32(data, size, cursor, tId) || !ReadU32(data, size, cursor, pId) ||
                                !ReadU32(data, size, cursor, vId) ||
                                tId >= strings.size() || pId >= strings.size() || vId >= strings.size())
                            {
                                err = "Corrupt .nuib state setter";
                                return nullptr;
                            }
                            st.Setters.push_back(UIStateSetter{ strings[tId], strings[pId], strings[vId] });
                        }
                        grp.States.push_back(std::move(st));
                    }
                    elem->VisualStateGroups.push_back(std::move(grp));
                }

                uint32_t triggerCount = 0;
                if (!ReadU32(data, size, cursor, triggerCount))
                {
                    err = "Corrupt .nuib trigger count";
                    return nullptr;
                }
                elem->Triggers.reserve(triggerCount);
                for (uint32_t t = 0; t < triggerCount; ++t)
                {
                    uint32_t evEnum = 0, bindId = 0, cmpId = 0, actCount = 0;
                    if (!ReadU32(data, size, cursor, evEnum) || !ReadU32(data, size, cursor, bindId) ||
                        !ReadU32(data, size, cursor, cmpId) || !ReadU32(data, size, cursor, actCount) ||
                        bindId >= strings.size() || cmpId >= strings.size())
                    {
                        err = "Corrupt .nuib trigger";
                        return nullptr;
                    }
                    UITrigger tr;
                    tr.Event = static_cast<UITriggerEvent>(evEnum);
                    tr.BindingKey = strings[bindId];
                    tr.CompareValue = strings[cmpId];
                    tr.Actions.reserve(actCount);
                    for (uint32_t a = 0; a < actCount; ++a)
                    {
                        uint32_t kindEnum = 0, tId = 0, pId = 0, vId = 0;
                        if (!ReadU32(data, size, cursor, kindEnum) || !ReadU32(data, size, cursor, tId) ||
                            !ReadU32(data, size, cursor, pId) || !ReadU32(data, size, cursor, vId) ||
                            tId >= strings.size() || pId >= strings.size() || vId >= strings.size())
                        {
                            err = "Corrupt .nuib trigger action";
                            return nullptr;
                        }
                        tr.Actions.push_back(UITriggerAction{ static_cast<UIActionKind>(kindEnum), strings[tId], strings[pId], strings[vId] });
                    }
                    elem->Triggers.push_back(std::move(tr));
                }
            }

            uint32_t childCount = 0;
            if (!ReadU32(data, size, cursor, childCount))
            {
                err = "Corrupt .nuib child count";
                return nullptr;
            }
            for (uint32_t i = 0; i < childCount; ++i)
            {
                Ref<UIElement> child = ReadBinaryNode(data, size, cursor, version, strings, err);
                if (!child)
                    return nullptr;
                elem->AddChild(child);
            }
            return elem;
        }
    }

    Ref<UIElement> LoadXmlString(std::string_view xml, std::string* outError)
    {
        XmlParser parser{ xml, 0, {} };
        Ref<UIElement> root = parser.ParseElement();
        if (!root && outError)
            *outError = parser.Error;
        return root;
    }

    std::string SaveXmlString(const UIElement& root)
    {
        std::string out;
        WriteXmlElement(root, 0, out);
        return out;
    }

    Ref<UIElement> LoadXmlFile(const std::filesystem::path& path, std::string* outError)
    {
        std::ifstream in(path);
        if (!in.is_open())
        {
            if (outError) *outError = "Could not open '" + path.string() + "'";
            return nullptr;
        }
        std::stringstream ss;
        ss << in.rdbuf();
        return LoadXmlString(ss.str(), outError);
    }

    bool SaveXmlFile(const UIElement& root, const std::filesystem::path& path)
    {
        std::ofstream out(path);
        if (!out.is_open())
            return false;
        out << SaveXmlString(root);
        return out.good();
    }

    bool CookToBinary(const UIElement& root, std::vector<uint8_t>& outBytes)
    {
        BinaryCooker cooker;
        cooker.EmitNode(root);

        outBytes.clear();
        WriteU32(outBytes, kNuibMagic);
        WriteU32(outBytes, kNuibVersion);
        WriteU32(outBytes, static_cast<uint32_t>(cooker.Strings.size()));
        for (const std::string& s : cooker.Strings)
        {
            WriteU32(outBytes, static_cast<uint32_t>(s.size()));
            outBytes.insert(outBytes.end(), s.begin(), s.end());
        }
        outBytes.insert(outBytes.end(), cooker.NodeStream.begin(), cooker.NodeStream.end());
        return true;
    }

    Ref<UIElement> LoadBinary(const uint8_t* data, size_t size, std::string* outError)
    {
        if (!data || size < 12)
        {
            if (outError) *outError = "Invalid .nuib buffer";
            return nullptr;
        }
        size_t cursor = 0;
        uint32_t magic = 0, version = 0, strCount = 0;
        if (!ReadU32(data, size, cursor, magic) || magic != kNuibMagic ||
            !ReadU32(data, size, cursor, version) || (version != 1u && version != kNuibVersion) ||
            !ReadU32(data, size, cursor, strCount))
        {
            if (outError) *outError = "Invalid .nuib header or unsupported version";
            return nullptr;
        }
        std::vector<std::string> strings;
        strings.reserve(strCount);
        for (uint32_t i = 0; i < strCount; ++i)
        {
            uint32_t len = 0;
            if (!ReadU32(data, size, cursor, len) || cursor + len > size)
            {
                if (outError) *outError = "Corrupt .nuib string table";
                return nullptr;
            }
            strings.emplace_back(reinterpret_cast<const char*>(data + cursor), len);
            cursor += len;
        }
        std::string err;
        Ref<UIElement> root = ReadBinaryNode(data, size, cursor, version, strings, err);
        if (!root && outError)
            *outError = err;
        return root;
    }

    bool CookFile(const std::filesystem::path& nuiPath, const std::filesystem::path& nuibPath, std::string* outError)
    {
        Ref<UIElement> root = LoadXmlFile(nuiPath, outError);
        if (!root)
            return false;
        std::vector<uint8_t> bytes;
        if (!CookToBinary(*root, bytes))
            return false;
        std::ofstream out(nuibPath, std::ios::binary);
        if (!out.is_open())
        {
            if (outError) *outError = "Could not write '" + nuibPath.string() + "'";
            return false;
        }
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return out.good();
    }

    Ref<UIElement> LoadUI(const std::filesystem::path& path, std::string* outError)
    {
        std::filesystem::path nuibPath = path;
        nuibPath.replace_extension(".nuib");
        if (std::filesystem::exists(nuibPath))
        {
            std::ifstream in(nuibPath, std::ios::binary);
            if (in.is_open())
            {
                std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                return LoadBinary(bytes.data(), bytes.size(), outError);
            }
        }
        std::filesystem::path nuiPath = path;
        if (nuiPath.extension() != ".nui" && !std::filesystem::exists(nuiPath))
            nuiPath.replace_extension(".nui");
        return LoadXmlFile(nuiPath, outError);
    }

    UIElement* FindByName(UIElement& root, std::string_view name)
    {
        if (root.Name == name)
            return &root;
        for (const auto& child : root.GetChildren())
        {
            if (UIElement* found = FindByName(*child, name))
                return found;
        }
        return nullptr;
    }
}

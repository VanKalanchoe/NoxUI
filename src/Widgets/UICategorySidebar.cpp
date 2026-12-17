#include "NoxUI/Widgets/UICategorySidebar.h"

#include <algorithm>
#include <cctype>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UITheme.h"
#include "NoxUI/Widgets/UIButton.h"
#include "NoxUI/Widgets/UILabel.h"
#include "NoxUI/Widgets/UIScrollView.h"
#include "NoxUI/Widgets/UITextInput.h"

namespace NoxUI
{
    namespace
    {
        std::string Lower(std::string_view text)
        {
            std::string out(text);
            for (char& c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        std::string Upper(std::string_view text)
        {
            std::string out(text);
            for (char& c : out)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return out;
        }

        bool ThemeWantsColorIcons()
        {
            const UIContext* ctx = UIContext::GetCurrent();
            return ctx && ctx->GetTheme() && ctx->GetTheme()->GetSetting("category_icons") == "color";
        }
    }

    UICategorySidebar::UICategorySidebar(std::vector<Item> items, std::string selectedId, std::function<void(const std::string&)> onSelect)
        : UIStackBox(UIOrientation::Vertical, 10.0f)
        , OnSelect(std::move(onSelect))
        , m_Items(std::move(items))
        , m_Selected(std::move(selectedId))
    {
        StyleClass = "Sidebar";
        DrawBackground = true;
        WidthMode = UISizeMode::Fixed;
        HeightMode = UISizeMode::Fill;
        FixedSize = { 264.0f, 0.0f };
        Padding = UIThickness::All(12.0f);

        m_Search = Ref<UITextInput>(new UITextInput("", "Search"));
        m_Search->WidthMode = UISizeMode::Fill;
        m_Search->OnChanged = [this](const std::string& query)
        {
            Rebuild();
            if (OnSearchChanged)
                OnSearchChanged(query);
        };
        AddChild(m_Search);

        m_List = Ref<UIScrollView>(new UIScrollView());
        m_List->WidthMode = UISizeMode::Fill;
        m_List->HeightMode = UISizeMode::Fill;
        m_List->ChildSpacing = 2.0f;
        AddChild(m_List);

        m_ColorIcons = ThemeWantsColorIcons();
        SetItems(std::move(m_Items)); // (grouped; the first item picked when none is)
    }

    void UICategorySidebar::SetItems(std::vector<Item> items)
    {
        // One block per group, in the order the groups first come (pages added in any order never show a group's label twice);
        // inside a group the items keep their order.
        std::vector<std::string> groups;
        for (const Item& item : items)
            if (std::find(groups.begin(), groups.end(), item.Group) == groups.end())
                groups.push_back(item.Group);
        m_Items.clear();
        m_Items.reserve(items.size());
        for (const std::string& group : groups)
            for (Item& item : items)
                if (item.Group == group)
                    m_Items.push_back(std::move(item));
        const bool known = std::any_of(m_Items.begin(), m_Items.end(), [this](const Item& item) { return item.Id == m_Selected; });
        if (!known)
            m_Selected = m_Items.empty() ? std::string() : m_Items.front().Id;
        Rebuild();
    }

    void UICategorySidebar::SetSelected(const std::string& id, bool notify)
    {
        if (id == m_Selected)
            return;
        m_Selected = id;
        RefreshLooks();
        if (notify && OnSelect)
            OnSelect(m_Selected);
    }

    void UICategorySidebar::SetQuery(const std::string& query, bool notify)
    {
        m_Search->Text = query;
        Rebuild();
        if (notify && OnSearchChanged)
            OnSearchChanged(query);
    }

    const std::string& UICategorySidebar::GetQuery() const
    {
        return m_Search->Text;
    }

    void UICategorySidebar::SetSearchPlaceholder(const std::string& text)
    {
        m_Search->Placeholder = text;
    }

    std::vector<std::string> UICategorySidebar::GetVisibleIds() const
    {
        std::vector<std::string> ids;
        ids.reserve(m_Rows.size());
        for (const auto& [id, row] : m_Rows)
            ids.push_back(id);
        return ids;
    }

    bool UICategorySidebar::Matches(const Item& item, const std::string& query) const
    {
        if (query.empty())
            return true;
        const std::string q = Lower(query);
        if (Lower(item.Label).find(q) != std::string::npos || Lower(item.Keywords).find(q) != std::string::npos)
            return true;
        return MatchCount && MatchCount(item, query) > 0;
    }

    void UICategorySidebar::Rebuild()
    {
        m_List->ClearChildren();
        m_Rows.clear();
        const std::string query = m_Search->Text;
        std::string group;
        bool first = true;
        for (const Item& item : m_Items)
        {
            if (!Matches(item, query))
                continue;
            if (!item.Group.empty() && (first || item.Group != group))
            {
                Ref<UILabel> label(new UILabel(Upper(item.Group), 13.0f));
                label->InlineStyle.TextToken = "TextFaint";
                label->Margin = UIThickness{ 12.0f, first ? 4.0f : 14.0f, 12.0f, 4.0f };
                label->HitTestMode = UIHitTestMode::None;
                m_List->AddChild(label);
            }
            group = item.Group;
            first = false;

            const std::string id = item.Id;
            Ref<UIButton> row(new UIButton(item.Label, [this, id]() { SetSelected(id, true); }));
            row->StyleClass = "SidebarItem";
            row->AutoIcon = false;
            row->Icon = item.Icon;
            row->AlignStart = true;
            row->WidthMode = UISizeMode::Fill;
            m_List->AddChild(row);
            m_Rows.emplace_back(id, row);
        }
        if (m_Rows.empty())
        {
            Ref<UILabel> none(new UILabel("Nothing matches", 15.0f));
            none->InlineStyle.TextToken = "TextMuted";
            none->Margin = UIThickness::Symmetric(12.0f, 8.0f);
            m_List->AddChild(none);
        }
        RefreshLooks();
    }

    void UICategorySidebar::RefreshLooks()
    {
        for (const auto& [id, row] : m_Rows)
        {
            row->StyleVariant = id == m_Selected ? "on" : "";
            const auto it = std::find_if(m_Items.begin(), m_Items.end(), [&](const Item& item) { return item.Id == id; });
            row->IconColor = (m_ColorIcons && it != m_Items.end()) ? it->Color : UIColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        }
    }

    void UICategorySidebar::OnUpdate(float)
    {
        // The theme can change while the window is open (a hot-reloaded .nstyle).
        const bool color = ThemeWantsColorIcons();
        if (color != m_ColorIcons)
        {
            m_ColorIcons = color;
            RefreshLooks();
        }
    }

    void UICategorySidebar::HashState(UIStateHasher& h) const
    {
        UIStackBox::HashState(h);
        h(m_Selected, m_Search, m_List, m_ColorIcons);
    }
}

#include "NoxUI/Widgets/UISettingsView.h"

#include <algorithm>
#include <cctype>

#include "NoxUI/Core/UIBuilder.h"
#include "NoxUI/Widgets/UILabel.h"
#include "NoxUI/Widgets/UIScrollView.h"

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

        // What the search reads in one row: a property row's label, every other label's text, not the values in fields.
        void CollectSearchText(const UIElement& element, std::string& out)
        {
            if (const auto* row = dynamic_cast<const UIPropertyRow*>(&element))
            {
                if (!row->GetChildren().empty() && row->GetChildren().front())
                    CollectSearchText(*row->GetChildren().front(), out);
                return;
            }
            if (const auto* label = dynamic_cast<const UILabel*>(&element))
            {
                out += label->Text;
                out += '\n';
                return;
            }
            for (const Ref<UIElement>& child : element.GetChildren())
                if (child)
                    CollectSearchText(*child, out);
        }

        bool RowMatches(const UIElement& row, const std::string& lowerQuery)
        {
            std::string text;
            CollectSearchText(row, text);
            return Lower(text).find(lowerQuery) != std::string::npos;
        }
    }

    UISettingsView::UISettingsView()
        : UIStackBox(UIOrientation::Horizontal, 0.0f)
    {
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        StyleClass = "Surface";
        DrawBackground = true;

        m_Sidebar = Ref<UICategorySidebar>(new UICategorySidebar());
        m_Sidebar->MatchCount = [this](const UICategorySidebar::Item& item, const std::string& query) { return CountMatches(item.Id, query); };
        m_Sidebar->OnSelect = [this](const std::string& id)
        {
            m_Selected = id;
            ShowSelectedPage();
            if (OnSelect)
                OnSelect(id);
        };
        m_Sidebar->OnSearchChanged = [this](const std::string& query)
        {
            m_Query = query;
            ApplySearch();
        };
        AddChild(m_Sidebar);

        Ref<UIScrollView> scroll(new UIScrollView());
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        AddChild(scroll);
        m_PageHost = Ref<UIStackBox>(new UIStackBox(UIOrientation::Vertical, 0.0f));
        m_PageHost->WidthMode = UISizeMode::Fill;
        m_PageHost->Padding = UIThickness{ 32.0f, 24.0f, 32.0f, 32.0f };
        scroll->AddChild(m_PageHost);
    }

    void UISettingsView::Clear()
    {
        m_Pages.clear();
        m_Items.clear();
        m_PageHost->ClearChildren();
    }

    UIPropertyRows UISettingsView::AddPage(const UICategorySidebar::Item& category, const std::string& title, const std::string& subtitle,
                                           const std::string& subtitleTooltip, UIContext* context)
    {
        Page page;
        page.Id = category.Id;
        Ref<UIStackBox> root(new UIStackBox(UIOrientation::Vertical, 4.0f));
        root->WidthMode = UISizeMode::Fill;
        root->MaxSize.x = MaxPageWidth;
        root->AddChild(Label(title, 28.0f).Font("SemiBold").Get());
        if (!subtitle.empty())
        {
            Ref<UILabel> line = Label(subtitle, 16.0f).TextColor("TextMuted").Get();
            line->WordWrap = true;
            line->WidthMode = UISizeMode::Fill;
            std::string tooltip = subtitleTooltip;
            if (!TooltipFooter.empty())
                tooltip = tooltip.empty() ? TooltipFooter : tooltip + "\n\n" + TooltipFooter;
            line->Tooltip = tooltip;
            root->AddChild(line);
        }
        Ref<UILabel> notice = Label("", 15.0f).TextColor("Warning").Get();
        notice->WordWrap = true;
        notice->WidthMode = UISizeMode::Fill;
        notice->Visible = false;
        root->AddChild(notice);
        page.Notice = notice;
        page.Body = Ref<UIStackBox>(new UIStackBox(UIOrientation::Vertical, 8.0f));
        page.Body->WidthMode = UISizeMode::Fill;
        page.Body->Margin = UIThickness{ 0.0f, 18.0f, 0.0f, 0.0f };
        root->AddChild(page.Body);
        page.Root = root;
        m_Pages.push_back(page);
        m_Items.push_back(category);

        UIPropertyRows rows(page.Body, context);
        rows.SetStyle(RowStyle);
        return rows;
    }

    void UISettingsView::SetPageMaxWidth(const std::string& id, float width)
    {
        for (Page& page : m_Pages)
            if (page.Id == id && page.Root)
                page.Root->MaxSize.x = width;
    }

    void UISettingsView::Finish()
    {
        m_Sidebar->SetItems(m_Items);
        if (!m_Selected.empty())
            m_Sidebar->SetSelected(m_Selected);
        m_Selected = m_Sidebar->GetSelected();
        if (m_Sidebar->GetQuery() != m_Query)
            m_Sidebar->SetQuery(m_Query);
        ApplySearch();
        ShowSelectedPage();
    }

    void UISettingsView::SetSelected(const std::string& id)
    {
        m_Selected = id;
        m_Sidebar->SetSelected(id);
        ShowSelectedPage();
    }

    void UISettingsView::EnablePageWhen(const std::string& id, std::function<bool()> when, std::string reason)
    {
        for (const Page& page : m_Pages)
        {
            if (page.Id != id)
                continue;
            page.Body->VeilWhenDisabled = true;
            AppendSync(*page.Root, [body = page.Body.get(), notice = static_cast<UILabel*>(page.Notice.get()), when, reason]()
            {
                const bool enabled = !when || when();
                if (body->IsEnabled() != enabled)
                    body->SetEnabled(enabled);
                if (notice->Visible == enabled)
                    notice->Visible = !enabled;
                if (notice->Text != reason)
                    notice->Text = reason;
            });
        }
    }

    int UISettingsView::CountMatches(const std::string& id, const std::string& query) const
    {
        const std::string lower = Lower(query);
        int count = 0;
        for (const Page& page : m_Pages)
            if (page.Id == id)
                for (const Ref<UIElement>& row : page.Body->GetChildren())
                    if (row && RowMatches(*row, lower))
                        ++count;
        return count;
    }

    void UISettingsView::ShowSelectedPage()
    {
        m_PageHost->ClearChildren();
        for (const Page& page : m_Pages)
            if (page.Id == m_Selected)
                m_PageHost->AddChild(page.Root);
    }

    void UISettingsView::ApplySearch()
    {
        const std::string lower = Lower(m_Query);
        for (const Page& page : m_Pages)
            for (const Ref<UIElement>& row : page.Body->GetChildren())
                if (row)
                    row->Visibility = lower.empty() || RowMatches(*row, lower) ? UIVisibility::Visible : UIVisibility::Collapsed;
        const std::vector<std::string> visible = m_Sidebar->GetVisibleIds();
        if (!visible.empty() && std::find(visible.begin(), visible.end(), m_Selected) == visible.end())
            m_Sidebar->SetSelected(visible.front(), true);
    }

    void UISettingsView::HashState(UIStateHasher& h) const
    {
        UIStackBox::HashState(h);
        h(m_Sidebar, m_PageHost, m_Selected, m_Query);
    }
}

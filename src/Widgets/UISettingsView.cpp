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

        // A card of settings (UIPropertyRows::Card): its first child is the title row, the rest are rows.
        bool IsCard(const UIElement& element)
        {
            return element.StyleClass == "SettingsCard" && !element.GetChildren().empty();
        }

        // Shows the rows of `body` that match (all with an empty query) and returns how many do; a card counts its rows, shows all
        // of them when its title matches, and is hidden with none.
        int FilterRows(const UIStackBox& body, const std::string& lowerQuery, bool apply)
        {
            int count = 0;
            for (const Ref<UIElement>& child : body.GetChildren())
            {
                if (!child)
                    continue;
                if (IsCard(*child))
                {
                    const auto& rows = child->GetChildren();
                    const bool titleMatches = lowerQuery.empty() || RowMatches(*rows.front(), lowerQuery);
                    int inCard = 0;
                    for (size_t i = 1; i < rows.size(); ++i)
                    {
                        const bool match = titleMatches || RowMatches(*rows[i], lowerQuery);
                        inCard += match ? 1 : 0;
                        if (apply)
                            rows[i]->Visibility = match ? UIVisibility::Visible : UIVisibility::Collapsed;
                    }
                    if (apply)
                        child->Visibility = inCard > 0 || (titleMatches && rows.size() == 1) ? UIVisibility::Visible : UIVisibility::Collapsed;
                    count += inCard;
                    continue;
                }
                const bool match = lowerQuery.empty() || RowMatches(*child, lowerQuery);
                count += match ? 1 : 0;
                if (apply)
                    child->Visibility = match ? UIVisibility::Visible : UIVisibility::Collapsed;
            }
            return count;
        }
    }

    UISettingsView::UISettingsView()
        : UIStackBox(UIOrientation::Horizontal, 0.0f)
    {
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        StyleClass = "SettingsView"; // (the theme's "Surface" look in the built-in themes; DefaultDark makes its contents a page)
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

        // The page area (theme class SettingsMain: its fill, and its padding around the page) scrolls; the page in it is one
        // column (SettingsPage: max_width, align_self) -- centred in a wide window, never stretched across it.
        Ref<UIScrollView> scroll(new UIScrollView());
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        scroll->StyleClass = "SettingsMain";
        scroll->DrawBackground = true;
        AddChild(scroll);
        m_PageHost = Ref<UIStackBox>(new UIStackBox(UIOrientation::Vertical, 0.0f));
        m_PageHost->WidthMode = UISizeMode::Fill;
        m_PageHost->StyleClass = "SettingsMain";
        m_PageHost->PaddingFromStyle = true;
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
        root->StyleClass = "SettingsPage";
        root->WidthMode = UISizeMode::Fill;
        if (MaxPageWidth > 0.0f)
            root->InlineStyle.MaxWidth = MaxPageWidth;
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
        page.Body->StyleClass = "SettingsPageBody"; // (its gap: the space between cards)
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
                page.Root->InlineStyle.MaxWidth = width;
    }

    void UISettingsView::SetPageVariant(const std::string& id, const std::string& variant)
    {
        for (Page& page : m_Pages)
            if (page.Id == id && page.Root)
                page.Root->StyleVariant = variant;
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
                count += FilterRows(*page.Body, lower, false);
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
            FilterRows(*page.Body, lower, true);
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

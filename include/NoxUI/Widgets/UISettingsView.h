#pragma once

#include <functional>
#include <string>
#include <vector>

#include "NoxUI/Layout/UILayout.h"
#include "NoxUI/Widgets/UICategorySidebar.h"
#include "NoxUI/Widgets/UIPropertyRows.h"

namespace NoxUI
{
    class UIContext;

    // A settings window in one piece: the category list (UICategorySidebar, with its search) at the left, the picked category's
    // page at the right -- a 28 px title, one muted line under it (the longer help in its tooltip), then the page's rows and cards
    // (UIPropertyRows::Card). Theme classes: SettingsView (the window; child_variant for what is inside), SettingsMain (the page
    // area: fill, padding), SettingsPage (the page column: max_width, align_self), SettingsPageBody (gap: between cards).
    //
    // The search hides every row of every page (a direct child of a page's body, or a row of a card there) whose text does not
    // contain it, ignoring case (a card whose title matches keeps its rows; a card with none left is hidden): a
    // property row's label and the other labels' text under it (headers, notes, button texts), never the values in fields and
    // choices. A category with no row left drops out of the list, and the first one still listed is shown when the picked one
    // dropped out. Rows are hidden through Visibility (Collapsed), so a row's own ShowWhen (which sets Visible) keeps working.
    class UISettingsView : public UIStackBox
    {
    public:
        NOXUI_STATE_HASH(UISettingsView)
        UISettingsView();

        // Every page and category goes (to build them again); the picked category and the search text stay.
        void Clear();
        // A new page under its category in the list; its rows go into the returned builder (with RowStyle).
        UIPropertyRows AddPage(const UICategorySidebar::Item& category, const std::string& title, const std::string& subtitle,
                               const std::string& subtitleTooltip = {}, UIContext* context = nullptr);
        // After the last AddPage: the list shows the categories, the picked page (else the first) is shown, the search applies.
        void Finish();

        void SetSelected(const std::string& id);
        const std::string& GetSelected() const { return m_Selected; }
        const std::string& GetQuery() const { return m_Query; }
        const Ref<UICategorySidebar>& GetSidebar() const { return m_Sidebar; }
        // A page that does not apply while `when` is false (another setting replaces it): its rows are greyed out and take no
        // input, and `reason` shows in the warning colour under the page's title. Call after AddPage.
        void EnablePageWhen(const std::string& id, std::function<bool()> when, std::string reason);
        // A page wider than the others (a table such as Project Settings > Input). Call after AddPage.
        void SetPageMaxWidth(const std::string& id, float width);
        // A page in another look of the theme: SettingsPage.<variant> (the editor's theme has "wide" for a table). Call after AddPage.
        void SetPageVariant(const std::string& id, const std::string& variant);
        // How many of a page's rows match `query` (what the list counts).
        int CountMatches(const std::string& id, const std::string& query) const;

        // The rows' look on every page added from now on.
        UIPropertyRows::Style RowStyle;
        // Added to every page's tooltip line, after the page's own (e.g. "Saved in the project file at each change.").
        std::string TooltipFooter;
        // The widest a page gets (title, rows and their fields); 0 (the default): the theme's (SettingsPage max_width, centred by
        // its align_self), so a wide window does not stretch the rows across it. Pages added from now on.
        float MaxPageWidth = 0.0f;
        // A category was picked (by a click or because the search dropped the one picked).
        std::function<void(const std::string&)> OnSelect;

    private:
        struct Page
        {
            std::string Id;
            Ref<UIElement> Root;  // title, one muted line, Body
            Ref<UIStackBox> Body; // the rows (what the search filters)
            Ref<UIElement> Notice; // why the page does not apply now (EnablePageWhen; hidden otherwise)
        };

        void ShowSelectedPage();
        void ApplySearch();

        Ref<UICategorySidebar> m_Sidebar;
        Ref<UIStackBox> m_PageHost;
        std::vector<Page> m_Pages;
        std::vector<UICategorySidebar::Item> m_Items;
        std::string m_Selected;
        std::string m_Query;
    };
}

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "NoxUI/Layout/UILayout.h"

namespace NoxUI
{
    class UIButton;
    class UIScrollView;
    class UITextInput;

    // A settings window's category list: a search field at the top, then one row per category (icon + name) under group labels,
    // the picked one drawn "on". Typing filters the rows (a category stays while its name, its keywords or -- through MatchCount
    // -- something on its page matches) and tells the page (OnSearchChanged) so it can filter its own rows.
    // Icons: one colour (the row's text colour) unless the theme's setting "category_icons" is "color", then each item's Color.
    class UICategorySidebar : public UIStackBox
    {
    public:
        NOXUI_STATE_HASH(UICategorySidebar)

        struct Item
        {
            std::string Id;
            std::string Label;
            std::string Icon;     // "<set>:<icon>" of UISvgIcons (empty: none)
            std::string Group;    // rows of one group follow its label; empty: no label
            std::string Keywords; // more words the search finds the category by (its settings' names)
            UIColor Color{ 0.0f, 0.0f, 0.0f, 0.0f }; // the icon's colour for "category_icons: color"
        };

        explicit UICategorySidebar(std::vector<Item> items = {}, std::string selectedId = {},
                                   std::function<void(const std::string&)> onSelect = {});

        // The items of one Group go together under its label, the groups in the order they first come.
        void SetItems(std::vector<Item> items);
        const std::vector<Item>& GetItems() const { return m_Items; }
        void SetSelected(const std::string& id, bool notify = false);
        const std::string& GetSelected() const { return m_Selected; }
        void SetQuery(const std::string& query, bool notify = false);
        const std::string& GetQuery() const;
        // The ids of the rows shown for the current search, in order.
        std::vector<std::string> GetVisibleIds() const;

        std::function<void(const std::string&)> OnSelect;
        std::function<void(const std::string&)> OnSearchChanged;
        // How many of a category's settings match the search (its page's rows); a category with none whose name and keywords do
        // not match either is hidden while searching.
        std::function<int(const Item&, const std::string& query)> MatchCount;

        void SetSearchPlaceholder(const std::string& text);

    protected:
        void OnUpdate(float dt) override;

    private:
        bool Matches(const Item& item, const std::string& query) const;
        void Rebuild();
        void RefreshLooks();

        std::vector<Item> m_Items;
        std::string m_Selected;
        Ref<UITextInput> m_Search;
        Ref<UIScrollView> m_List;
        std::vector<std::pair<std::string, Ref<UIButton>>> m_Rows;
        bool m_ColorIcons = false;
    };
}

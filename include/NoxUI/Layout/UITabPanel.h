#pragma once

#include <functional>
#include <string>
#include <vector>

#include "NoxUI/Layout/UILayout.h"

namespace NoxUI
{
    class UIButton;
    class UIContext;

    // Dockable tabbed panel container (tab strip + active content host).
    class UITabPanel : public UIStackBox
    {
    public:
        NOXUI_STATE_HASH(UITabPanel)
        UITabPanel();

        size_t AddTab(const std::string& title, const Ref<UIElement>& content);
        size_t InsertTab(size_t index, const std::string& title, const Ref<UIElement>& content);
        size_t ComputeTabInsertIndex(float pointerX, float& outInsertX) const;
        bool RemoveTab(size_t index);
        bool DetachTabToWindow(size_t index, UIContext& context);
        void SetActiveTab(size_t index);
        size_t GetActiveTab() const { return m_ActiveIndex; }
        size_t GetTabCount() const { return m_Tabs.size(); }

        const std::string& GetTabTitle(size_t index) const;
        // (Not for a dock space's tabs: it finds its panels by title.)
        void SetTabTitle(size_t index, const std::string& title);
        Ref<UIElement> GetTabContent(size_t index) const;
        // A muted text after a tab's title (UIButton::Badge: a count). Empty for none.
        void SetTabBadge(size_t index, const std::string& badge);
        // The badge a tab gets when it is added (a dock space keeps its panels' badges by title, so a panel moved to another
        // node keeps its count). Empty function: none.
        std::function<std::string(const std::string& title)> TabBadgeFor;

        const Ref<UIStackBox>& GetTabBar() const { return m_TabBar; }
        const Ref<UIStackBox>& GetContentHost() const { return m_ContentHost; }
        void SetTabBarVisible(bool visible);
        void SetShowUndockCornerHandle(bool show);
        bool GetShowUndockCornerHandle() const { return m_ShowUndockCornerHandle; }

        // Fired when a tab is dragged past the tear-out threshold while pressed.
        std::function<void(size_t index, UIVec2 pointerPos)> OnTabDragOut;
        // Fired when the active tab changes.
        std::function<void(size_t index)> OnActiveTabChanged;

        // Tabs with a close mark (an X at the right end of the open tab and of a tab under the mouse; a middle click closes too)
        // and a menu on a right click: they ask through OnTabClose / OnTabContextMenu, which remove the tab themselves (a dock
        // space). Off: neither (the tabs only switch and tear out).
        void SetTabsClosable(bool closable);
        bool GetTabsClosable() const { return m_TabsClosable; }
        std::function<void(size_t index)> OnTabClose;
        std::function<void(size_t index, const UIRect& tabRect)> OnTabContextMenu;

    protected:
        void ArrangeChildren(const UIRect& contentRect) override;

    private:
        struct TabEntry
        {
            std::string Title;
            Ref<UIButton> Button;
            Ref<UIElement> Content;
        };

        size_t FindTabIndex(const UIButton* btn) const;
        void RefreshTabStyles();
        void RefreshCornerHandleVisibility();
        void HookTabButtonClose(TabEntry& entry);

        Ref<UIStackBox> m_TabBar;
        Ref<UIStackBox> m_ContentHost;
        Ref<UIElement> m_CornerHandle;
        std::vector<TabEntry> m_Tabs;
        size_t m_ActiveIndex = 0;
        bool m_ShowUndockCornerHandle = false;
        bool m_TabsClosable = false;
    };
}

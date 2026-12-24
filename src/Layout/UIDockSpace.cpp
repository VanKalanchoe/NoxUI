#include "NoxUI/Layout/UIDockSpace.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <yaml-cpp/yaml.h>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIViewportManager.h"
#include "NoxUI/Layout/UILayout.h"
#include "NoxUI/Layout/UITabPanel.h"
#include "NoxUI/Layout/UIWindow.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Widgets/UIMenu.h"

namespace NoxUI
{
    namespace
    {
        UIRect CenterBox(UIVec2 center, float halfSize)
        {
            return { { center.x - halfSize, center.y - halfSize }, { center.x + halfSize, center.y + halfSize } };
        }

        class UIDockSplitterElement final : public UIElement
        {
        public:

            void HashState(UIStateHasher& h) const override

            {

                UIElement::HashState(h);

                h(static_cast<const void*>(&m_Owner)); // (painted from the dock space's state: its own HashState)

            }

            const std::type_info& StateHashClass() const override { return typeid(UIDockSplitterElement); }
            explicit UIDockSplitterElement(const UIDockSpace& owner) : m_Owner(owner)
            {
                HitTestMode = UIHitTestMode::None;
                DrawBackground = false;
            }

        protected:
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                m_Owner.PaintSplittersOverlay(drawList, theme);
            }

        private:
            const UIDockSpace& m_Owner;
        };

        // The docked tab panels' parent: lays them out in their nodes' rects (the dock space's split tree, ArrangePanels) -- once,
        // not first in the whole area and then again in their nodes (the layout cache keeps an arrange for the rect it was given;
        // two rects a frame would arrange everything inside every frame).
        class UIDockHostElement final : public UIElement
        {
        public:
            void HashState(UIStateHasher& h) const override
            {
                UIElement::HashState(h); // (laid out from the dock space's state: its parent, whose own state the layout keys take)
            }
            const std::type_info& StateHashClass() const override { return typeid(UIDockHostElement); }

            std::function<void(const UIRect&)> ArrangePanels;

        protected:
            void ArrangeChildren(const UIRect& contentRect) override
            {
                if (ArrangePanels)
                    ArrangePanels(contentRect);
            }
        };

        void CollectDockedPanels(const UIDockNode* node, std::vector<const UIElement*>& out)
        {
            if (!node)
                return;
            if (node->TabPanel)
                out.push_back(node->TabPanel.get());
            CollectDockedPanels(node->First.get(), out);
            CollectDockedPanels(node->Second.get(), out);
        }

        class UIDockOverlayElement final : public UIElement
        {
        public:

            void HashState(UIStateHasher& h) const override

            {

                UIElement::HashState(h);

                h(static_cast<const void*>(&m_Owner)); // (painted from the dock space's state: its own HashState)

            }

            const std::type_info& StateHashClass() const override { return typeid(UIDockOverlayElement); }
            explicit UIDockOverlayElement(const UIDockSpace& owner) : m_Owner(owner)
            {
                HitTestMode = UIHitTestMode::None;
                DrawBackground = false;
            }

        protected:
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                m_Owner.PaintOverlay(drawList, theme);
            }

        private:
            const UIDockSpace& m_Owner;
        };
    }

    UIDockSpace::UIDockSpace()
    {
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        HitTestMode = UIHitTestMode::Self;
        ClipChildren = true;
        DrawBackground = false;
        StyleClass = "DockSpace"; // (its gap: the room between docked panels)

        Ref<UIDockHostElement> dockHost(new UIDockHostElement());
        dockHost->ArrangePanels = [this](const UIRect& rect)
        {
            // (a panel in no node -- none normally -- takes the whole area, as before; the docked ones their nodes' rects)
            std::vector<const UIElement*> docked;
            CollectDockedPanels(m_RootNode.get(), docked);
            for (const auto& child : m_DockHost->GetChildren())
            {
                if (child->Visible && std::find(docked.begin(), docked.end(), child.get()) == docked.end())
                    child->Arrange(rect);
            }
            if (m_RootNode)
                ArrangeNode(m_RootNode, rect);
        };
        m_DockHost = dockHost;
        m_DockHost->HitTestMode = UIHitTestMode::PassThrough;
        AddChild(m_DockHost);

        m_SplitterHost = Ref<UIElement>(new UIDockSplitterElement(*this));
        AddChild(m_SplitterHost);

        m_FloatHost = Ref<UIAnchorBox>(new UIAnchorBox());
        m_FloatHost->HitTestMode = UIHitTestMode::PassThrough;
        AddChild(m_FloatHost);

        m_OverlayHost = Ref<UIElement>(new UIDockOverlayElement(*this));
        AddChild(m_OverlayHost);
    }

    Ref<UITabPanel> UIDockSpace::CreateLeafTabPanel()
    {
        Ref<UITabPanel> panel(new UITabPanel());
        panel->StyleClass = "DockPanel"; // (a docked panel: drawn as "Panel" by the built-in themes; a theme can size what is inside)
        panel->GetContentHost()->Padding = UIThickness::All(4.0f);
        panel->SetTabsClosable(m_TabsClosable);
        HookTabPanel(panel);
        m_DockHost->AddChild(panel);
        return panel;
    }

    void UIDockSpace::HookTabPanel(const Ref<UITabPanel>& tabPanel)
    {
        UITabPanel* rawPanel = tabPanel.get();
        tabPanel->TabBadgeFor = [this](const std::string& title)
        {
            const auto it = m_PanelBadges.find(title);
            return it != m_PanelBadges.end() ? it->second : std::string();
        };
        tabPanel->OnActiveTabChanged = [this](size_t)
        {
            MarkLayoutDirty();
        };
        tabPanel->OnTabClose = [this, rawPanel](size_t tabIdx)
        {
            if (tabIdx < rawPanel->GetTabCount())
                ClosePanel(std::string(rawPanel->GetTabTitle(tabIdx)));
        };
        tabPanel->OnTabContextMenu = [this, rawPanel](size_t tabIdx, const UIRect& tabRect)
        {
            if (tabIdx < rawPanel->GetTabCount())
                ShowTabMenu(rawPanel->GetTabTitle(tabIdx), tabRect);
        };
        tabPanel->OnTabDragOut = [this, rawPanel](size_t tabIdx, UIVec2 pointerPos)
        {
            if (tabIdx >= rawPanel->GetTabCount())
                return;

            if (Ref<UIDockNode> owner = FindNodeByTabPanel(m_RootNode, rawPanel);
                owner && HasFlag(owner->Flags, UIDockNodeFlags::NoUndocking))
            {
                return;
            }

            const std::string title = rawPanel->GetTabTitle(tabIdx);
            Ref<UIElement> content = rawPanel->GetTabContent(tabIdx);
            const UIRect panelBounds = rawPanel->GetBounds();
            if (panelBounds.Width() > 1.0f && panelBounds.Height() > 1.0f)
                m_PreferredPanelSizes[title] = { panelBounds.Width(), panelBounds.Height() };

            m_ActiveDragTitle = title;
            m_ActiveDragDesiredSize = m_PreferredPanelSizes.contains(title)
                ? m_PreferredPanelSizes.at(title)
                : UIVec2{ panelBounds.Width(), panelBounds.Height() };

            const bool isCompactBar = panelBounds.Height() > 0.0f && panelBounds.Height() < 80.0f;
            const float minW = isCompactBar ? 340.0f : 300.0f;
            const float maxW = isCompactBar ? 540.0f : 680.0f;
            const float minH = isCompactBar ? 68.0f : 220.0f;
            const float maxH = isCompactBar ? 88.0f : 520.0f;
            UIVec2 floatSize{
                std::clamp(panelBounds.Width(), minW, maxW),
                std::clamp(panelBounds.Height(), minH, maxH)
            };

            rawPanel->RemoveTab(tabIdx);
            CompactTree();

            // Place floating window so its titlebar is right under the cursor (in dock-local coords, clamped below MenuBar).
            const UIRect& dockBounds = GetBounds();
            UIVec2 spawnPos{
                std::max(0.0f, pointerPos.x - dockBounds.Min.x - floatSize.x * 0.35f),
                std::max(0.0f, pointerPos.y - dockBounds.Min.y - 14.0f)
            };
            FloatPanel(title, content, spawnPos, floatSize, true);
        };
    }

    void UIDockSpace::BringFloatingWindowToFront(UIWindow* win)
    {
        if (!win || !m_FloatHost)
            return;
        Ref<UIWindow> target;
        auto it = std::find_if(m_FloatingWindows.begin(), m_FloatingWindows.end(),
            [win](const Ref<UIWindow>& w) { return w.get() == win; });
        if (it == m_FloatingWindows.end() || it + 1 == m_FloatingWindows.end())
            return;
        target = *it;
        m_FloatingWindows.erase(it);
        m_FloatingWindows.push_back(target);
        m_FloatHost->RemoveChild(target);
        m_FloatHost->AddChild(target);
    }

    void UIDockSpace::HookFloatingWindow(const Ref<UIWindow>& win)
    {
        UIWindow* rawWin = win.get();
        win->OnActivate = [this, rawWin]()
        {
            BringFloatingWindowToFront(rawWin);
        };
        win->OnDragMove = [this, rawWin](UIVec2 pointerPos)
        {
            const std::string& title = rawWin->GetTitle();
            m_ActiveDragTitle = title;
            if (auto it = m_PreferredPanelSizes.find(title); it != m_PreferredPanelSizes.end())
                m_ActiveDragDesiredSize = it->second;
            else
                m_ActiveDragDesiredSize = rawWin->FixedSize;

            // Only promote to an external OS viewport once the cursor genuinely leaves the main OS window
            // (so dragging Toolbar or side panels near the MenuBar or edges stays an instant in-window float).
            UIRect promoteBounds = GetBounds();
            if (UIContext* ctx = GetContext(); ctx && ctx->GetRoot())
                promoteBounds = ctx->GetRoot()->GetBounds();
            constexpr float kOutMargin = 10.0f;
            const bool outsideMainWindow =
                pointerPos.x < promoteBounds.Min.x - kOutMargin ||
                pointerPos.x > promoteBounds.Max.x + kOutMargin ||
                pointerPos.y < promoteBounds.Min.y - kOutMargin ||
                pointerPos.y > promoteBounds.Max.y + kOutMargin;

            if (m_ViewportManager && outsideMainWindow)
            {
                Ref<UIElement> content;
                if (rawWin->GetContentBox() && !rawWin->GetContentBox()->GetChildren().empty())
                {
                    content = rawWin->GetContentBox()->GetChildren().front();
                    rawWin->GetContentBox()->RemoveChild(content);
                }
                const UIVec2 size = rawWin->FixedSize;
                const UIVec2 grabOffset{
                    std::clamp(pointerPos.x - rawWin->GetBounds().Min.x, 20.0f, std::max(40.0f, size.x - 40.0f)),
                    14.0f
                };
                const std::string titleCopy = title;

                // Close floating UIWindow first
                for (auto it = m_FloatingWindows.begin(); it != m_FloatingWindows.end(); ++it)
                {
                    if (it->get() == rawWin)
                    {
                        Ref<UIWindow> keep = *it;
                        CloseFloatingWindow(keep);
                        break;
                    }
                }
                ClearDockPreview();
                if (UIContext* ctx = GetContext())
                {
                    ctx->CaptureMouse(false);
                    ctx->ReleasePointerCapture();
                }

                m_ViewportManager->PromoteToViewport(titleCopy, content, size, grabOffset);
                return;
            }

            UpdateDockPreview(pointerPos);
        };

        win->OnDragEnd = [this, rawWin](UIVec2 pointerPos)
        {
            if (UIContext* ctx = GetContext())
                ctx->CaptureMouse(false);
            const std::string title = rawWin->GetTitle();
            m_ActiveDragTitle = title;
            if (auto it = m_PreferredPanelSizes.find(title); it != m_PreferredPanelSizes.end())
                m_ActiveDragDesiredSize = it->second;
            else
                m_ActiveDragDesiredSize = rawWin->FixedSize;

            UpdateDockPreview(pointerPos);
            if (HasActiveDropZone())
            {
                Ref<UIElement> content;
                if (rawWin->GetContentBox() && !rawWin->GetContentBox()->GetChildren().empty())
                {
                    content = rawWin->GetContentBox()->GetChildren().front();
                    rawWin->GetContentBox()->RemoveChild(content);
                }
                for (auto it = m_FloatingWindows.begin(); it != m_FloatingWindows.end(); ++it)
                {
                    if (it->get() == rawWin)
                    {
                        Ref<UIWindow> keep = *it;
                        CloseFloatingWindow(keep);
                        break;
                    }
                }
                CommitDockDrop(title, content);
            }
            else
            {
                ClearDockPreview();
                MarkLayoutDirty();
            }
            m_ActiveDragTitle.clear();
            m_ActiveDragDesiredSize = { 0.0f, 0.0f };
        };
    }

    void UIDockSpace::CloseFloatingWindow(const Ref<UIWindow>& win)
    {
        if (!win)
            return;
        m_FloatHost->RemoveChild(win);
        auto it = std::find(m_FloatingWindows.begin(), m_FloatingWindows.end(), win);
        if (it != m_FloatingWindows.end())
        {
            m_FloatingWindows.erase(it);
            MarkLayoutDirty();
        }
    }

    Ref<UIWindow> UIDockSpace::FloatPanel(
        const std::string& title,
        const Ref<UIElement>& content,
        UIVec2 pos,
        UIVec2 size,
        bool startDrag)
    {
        Ref<UIWindow> win(new UIWindow(title, {}));
        win->StyleClass = "DockPanel"; // (a floating panel is a docked panel too)
        UIWindow* rawWin = win.get();
        win->OnClose = [this, rawWin]()
        {
            if (m_TabsClosable)
            {
                ClosePanel(std::string(rawWin->GetTitle())); // (remembered: ReopenPanel floats it here again)
                return;
            }
            if (CanClosePanel && !CanClosePanel(rawWin->GetTitle()))
                return;
            for (const auto& w : m_FloatingWindows)
            {
                if (w.get() == rawWin)
                {
                    Ref<UIWindow> keep = w;
                    CloseFloatingWindow(keep);
                    break;
                }
            }
        };
        win->FixedSize = size;
        win->AnchorOffsets = { pos.x, pos.y, 0.0f, 0.0f };
        if (content)
        {
            content->Visible = true;
            content->WidthMode = UISizeMode::Fill;
            content->HeightMode = UISizeMode::Fill;
            win->AddContent(content);
        }
        HookFloatingWindow(win);
        m_FloatHost->AddChild(win);
        m_FloatingWindows.push_back(win);
        MarkLayoutDirty();

        if (startDrag)
        {
            win->BeginProgrammaticDrag();
            if (UIContext* ctx = GetContext())
            {
                ctx->CaptureMouse(true);
                ctx->SetPointerCapture(win);
            }
        }
        return win;
    }

    Ref<UIDockNode> UIDockSpace::AddPanel(
        const std::string& title,
        const Ref<UIElement>& content,
        UIDockDropZone zone,
        const std::string& targetTitle,
        float ratio,
        UIDockNodeFlags flags)
    {
        if (flags != UIDockNodeFlags::None)
            m_PanelFlags[title] = flags;
        Ref<UIDockNode> target;
        if (!targetTitle.empty())
            target = FindNodeByPanelTitle(targetTitle);
        if (!target)
            target = m_RootNode;
        Ref<UIDockNode> node = DockPanel(title, content, zone, target, ratio);
        const UIDockNodeFlags effectiveFlags = (flags != UIDockNodeFlags::None)
            ? flags
            : (m_PanelFlags.contains(title) ? m_PanelFlags.at(title) : UIDockNodeFlags::None);
        if (node && effectiveFlags != UIDockNodeFlags::None)
        {
            node->Flags = node->Flags | effectiveFlags;
            if (node->TabPanel)
            {
                const bool hideBar = HasFlag(node->Flags, UIDockNodeFlags::NoTabBar);
                const bool allowUndock = !HasFlag(node->Flags, UIDockNodeFlags::NoUndocking);
                node->TabPanel->SetTabBarVisible(!hideBar);
                node->TabPanel->SetShowUndockCornerHandle(hideBar && allowUndock);
                if (hideBar)
                    node->TabPanel->GetContentHost()->Padding = UIThickness::All(0.0f);
            }
        }
        return node;
    }

    Ref<UIDockNode> UIDockSpace::DockPanel(
        const std::string& title,
        const Ref<UIElement>& content,
        UIDockDropZone zone,
        const Ref<UIDockNode>& targetNode,
        float ratio,
        size_t insertTabIndex)
    {
        if (content)
            content->Visible = true;
        MarkLayoutDirty();

        const UIDockNodeFlags knownFlags = m_PanelFlags.contains(title) ? m_PanelFlags.at(title) : UIDockNodeFlags::None;
        auto applyLeafFlags = [knownFlags](const Ref<UIDockNode>& leaf)
        {
            if (!leaf || knownFlags == UIDockNodeFlags::None)
                return;
            leaf->Flags = leaf->Flags | knownFlags;
            if (leaf->TabPanel)
            {
                const bool hideBar = HasFlag(leaf->Flags, UIDockNodeFlags::NoTabBar);
                const bool allowUndock = !HasFlag(leaf->Flags, UIDockNodeFlags::NoUndocking);
                leaf->TabPanel->SetTabBarVisible(!hideBar);
                leaf->TabPanel->SetShowUndockCornerHandle(hideBar && allowUndock);
                if (hideBar)
                    leaf->TabPanel->GetContentHost()->Padding = UIThickness::All(0.0f);
            }
        };

        if (!m_RootNode)
        {
            Ref<UIDockNode> root(new UIDockNode());
            root->TabPanel = CreateLeafTabPanel();
            root->TabPanel->AddTab(title, content);
            applyLeafFlags(root);
            m_RootNode = root;
            return root;
        }

        // Outer zones split the root node itself.
        if (zone == UIDockDropZone::OuterLeft || zone == UIDockDropZone::OuterRight ||
            zone == UIDockDropZone::OuterTop || zone == UIDockDropZone::OuterBottom)
        {
            Ref<UIDockNode> newLeaf(new UIDockNode());
            newLeaf->TabPanel = CreateLeafTabPanel();
            newLeaf->TabPanel->AddTab(title, content);
            applyLeafFlags(newLeaf);

            Ref<UIDockNode> newRoot(new UIDockNode());
            const bool horizontal = (zone == UIDockDropZone::OuterLeft || zone == UIDockDropZone::OuterRight);
            const bool newIsFirst = (zone == UIDockDropZone::OuterLeft || zone == UIDockDropZone::OuterTop);
            newRoot->SplitDir = horizontal ? UIDockSplitDir::Horizontal : UIDockSplitDir::Vertical;
            newRoot->SplitRatio = std::clamp(newIsFirst ? ratio : (1.0f - ratio), 0.025f, 0.975f);
            newRoot->First = newIsFirst ? newLeaf : m_RootNode;
            newRoot->Second = newIsFirst ? m_RootNode : newLeaf;
            m_RootNode = newRoot;
            return newLeaf;
        }

        Ref<UIDockNode> target = targetNode ? targetNode : m_RootNode;
        // If target is a split node, descend to its first leaf for Center tabify, or split target directly.
        if (zone == UIDockDropZone::Center || zone == UIDockDropZone::None)
        {
            while (target && !target->IsLeaf())
                target = target->First ? target->First : target->Second;
            if (target && target->TabPanel)
            {
                const size_t idx = (insertTabIndex <= target->TabPanel->GetTabCount())
                    ? target->TabPanel->InsertTab(insertTabIndex, title, content)
                    : target->TabPanel->AddTab(title, content);
                target->TabPanel->SetActiveTab(idx);
                applyLeafFlags(target);
            }
            return target;
        }

        // Split target node into (existing | newLeaf).
        Ref<UIDockNode> existingCopy(new UIDockNode());
        existingCopy->SplitDir = target->SplitDir;
        existingCopy->Flags = target->Flags;
        existingCopy->SplitRatio = target->SplitRatio;
        existingCopy->First = target->First;
        existingCopy->Second = target->Second;
        existingCopy->TabPanel = target->TabPanel;
        target->Flags = UIDockNodeFlags::None;

        Ref<UIDockNode> newLeaf(new UIDockNode());
        newLeaf->TabPanel = CreateLeafTabPanel();
        newLeaf->TabPanel->AddTab(title, content);
        applyLeafFlags(newLeaf);

        const bool horizontal = (zone == UIDockDropZone::Left || zone == UIDockDropZone::Right);
        const bool newIsFirst = (zone == UIDockDropZone::Left || zone == UIDockDropZone::Top);

        target->TabPanel = nullptr;
        target->SplitDir = horizontal ? UIDockSplitDir::Horizontal : UIDockSplitDir::Vertical;
        target->SplitRatio = std::clamp(newIsFirst ? ratio : (1.0f - ratio), 0.025f, 0.975f);
        target->First = newIsFirst ? newLeaf : existingCopy;
        target->Second = newIsFirst ? existingCopy : newLeaf;
        return newLeaf;
    }

    void UIDockSpace::CompactTree()
    {
        if (!m_RootNode)
            return;
        if (CompactNode(m_RootNode))
            m_RootNode = nullptr;
    }

    bool UIDockSpace::CompactNode(Ref<UIDockNode>& node)
    {
        if (!node)
            return true;

        if (node->IsLeaf())
        {
            if (!node->TabPanel || node->TabPanel->GetTabCount() == 0)
            {
                if (node->TabPanel)
                    m_DockHost->RemoveChild(node->TabPanel);
                return true;
            }
            return false;
        }

        const bool firstEmpty = CompactNode(node->First);
        const bool secondEmpty = CompactNode(node->Second);
        if (firstEmpty && secondEmpty)
            return true;
        if (firstEmpty)
        {
            Ref<UIDockNode> keep = node->Second;
            node = keep;
        }
        else if (secondEmpty)
        {
            Ref<UIDockNode> keep = node->First;
            node = keep;
        }
        return false;
    }

    Ref<UIDockNode> UIDockSpace::FindNodeByPanelTitle(const std::string& title) const
    {
        return FindNodeByTitleRecursive(m_RootNode, title);
    }

    bool UIDockSpace::SetPanelFlags(const std::string& title, UIDockNodeFlags flags)
    {
        m_PanelFlags[title] = flags;
        Ref<UIDockNode> node = FindNodeByPanelTitle(title);
        if (!node)
            return false;

        node->Flags = flags;
        if (node->TabPanel)
        {
            const bool hideBar = HasFlag(node->Flags, UIDockNodeFlags::NoTabBar);
            const bool allowUndock = !HasFlag(node->Flags, UIDockNodeFlags::NoUndocking);
            node->TabPanel->SetTabBarVisible(!hideBar);
            node->TabPanel->SetShowUndockCornerHandle(hideBar && allowUndock);
            node->TabPanel->GetContentHost()->Padding = UIThickness::All(hideBar ? 0.0f : 4.0f);
        }
        return true;
    }

    void UIDockSpace::SetPanelBadge(const std::string& title, const std::string& badge)
    {
        auto it = m_PanelBadges.find(title);
        if (it != m_PanelBadges.end() && it->second == badge)
            return;
        if (badge.empty())
            m_PanelBadges.erase(title);
        else
            m_PanelBadges[title] = badge;
        if (Ref<UIDockNode> node = FindNodeByPanelTitle(title); node && node->TabPanel)
        {
            for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
                if (node->TabPanel->GetTabTitle(i) == title)
                    node->TabPanel->SetTabBadge(i, badge);
        }
        // (Not MarkLayoutDirty: that saves the layout file; the tab bar measures the new width on the next layout pass.)
    }

    Ref<UIWindow> UIDockSpace::FindFloatingWindow(const std::string& title) const
    {
        for (const auto& win : m_FloatingWindows)
            if (win && win->GetTitle() == title)
                return win;
        return nullptr;
    }

    bool UIDockSpace::HasPanel(const std::string& title) const
    {
        return FindNodeByPanelTitle(title) != nullptr || FindFloatingWindow(title) != nullptr ||
               (m_ViewportManager && m_ViewportManager->HasPanel(title));
    }

    bool UIDockSpace::RemovePanel(const std::string& title)
    {
        bool removed = false;
        if (Ref<UIDockNode> node = FindNodeByPanelTitle(title); node && node->TabPanel)
        {
            for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
            {
                if (node->TabPanel->GetTabTitle(i) == title)
                {
                    node->TabPanel->RemoveTab(i);
                    CompactTree();
                    removed = true;
                    break;
                }
            }
        }
        for (const auto& win : m_FloatingWindows)
        {
            if (win && win->GetTitle() == title)
            {
                Ref<UIWindow> keep = win;
                CloseFloatingWindow(keep);
                removed = true;
                break;
            }
        }
        if (removed)
            MarkLayoutDirty();
        return removed;
    }

    namespace
    {
        void CollectTitles(const UIDockNode* node, std::vector<std::string>& out)
        {
            if (!node)
                return;
            if (node->IsLeaf())
            {
                if (node->TabPanel)
                    for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
                        out.push_back(node->TabPanel->GetTabTitle(i));
                return;
            }
            CollectTitles(node->First.get(), out);
            CollectTitles(node->Second.get(), out);
        }

        // The nodes from `node` down to the leaf holding `title` (empty: not under it).
        bool PathToTitle(const Ref<UIDockNode>& node, const std::string& title, std::vector<Ref<UIDockNode>>& path)
        {
            if (!node)
                return false;
            path.push_back(node);
            if (node->IsLeaf())
            {
                if (node->TabPanel)
                    for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
                        if (node->TabPanel->GetTabTitle(i) == title)
                            return true;
            }
            else if (PathToTitle(node->First, title, path) || PathToTitle(node->Second, title, path))
                return true;
            path.pop_back();
            return false;
        }
    }

    UIContext* UIDockSpace::GetContext() const
    {
        return m_Context ? m_Context : UIContext::GetCurrent();
    }

    void UIDockSpace::SetTabsClosable(bool closable)
    {
        m_TabsClosable = closable;
        std::vector<const UIElement*> panels;
        CollectDockedPanels(m_RootNode.get(), panels);
        for (const UIElement* panel : panels)
            const_cast<UITabPanel*>(static_cast<const UITabPanel*>(panel))->SetTabsClosable(closable);
        if (!closable)
            m_ClosedPanels.clear();
    }

    UIDockSpace::ClosedPanel UIDockSpace::RestoreHint(const std::string& title) const
    {
        ClosedPanel hint;
        if (const Ref<UIWindow> win = FindFloatingWindow(title))
        {
            hint.Floating = true;
            hint.FloatPos = { win->AnchorOffsets.Left, win->AnchorOffsets.Top };
            hint.FloatSize = win->FixedSize;
            return hint;
        }
        std::vector<Ref<UIDockNode>> path;
        if (!PathToTitle(m_RootNode, title, path))
            return hint;
        const Ref<UIDockNode>& leaf = path.back();
        if (leaf->TabPanel && leaf->TabPanel->GetTabCount() > 1)
        {
            // One of a group of tabs: back into that group, at its place.
            for (size_t i = 0; i < leaf->TabPanel->GetTabCount(); ++i)
            {
                if (leaf->TabPanel->GetTabTitle(i) == title)
                    hint.TabIndex = i;
                else
                    hint.Near.push_back(leaf->TabPanel->GetTabTitle(i));
            }
            return hint;
        }
        if (path.size() < 2)
            return hint; // (the only panel)
        // A side of a split: that side of the other half again, as big as it was.
        const Ref<UIDockNode>& parent = path[path.size() - 2];
        const bool isFirst = parent->First == leaf;
        const bool horizontal = parent->SplitDir == UIDockSplitDir::Horizontal;
        hint.Zone = isFirst ? (horizontal ? UIDockDropZone::Left : UIDockDropZone::Top)
                            : (horizontal ? UIDockDropZone::Right : UIDockDropZone::Bottom);
        hint.Ratio = isFirst ? parent->SplitRatio : 1.0f - parent->SplitRatio;
        CollectTitles((isFirst ? parent->Second : parent->First).get(), hint.Near);
        return hint;
    }

    Ref<UIDockNode> UIDockSpace::FindCommonNode(const std::vector<std::string>& titles) const
    {
        std::vector<Ref<UIDockNode>> common;
        bool any = false;
        for (const std::string& title : titles)
        {
            std::vector<Ref<UIDockNode>> path;
            if (!PathToTitle(m_RootNode, title, path))
                continue;
            if (!any)
            {
                common = std::move(path);
                any = true;
                continue;
            }
            size_t same = 0;
            while (same < common.size() && same < path.size() && common[same] == path[same])
                ++same;
            common.resize(same);
        }
        return common.empty() ? nullptr : common.back();
    }

    bool UIDockSpace::ClosePanel(const std::string& title)
    {
        if (!FindNodeByPanelTitle(title) && !FindFloatingWindow(title))
            return false;
        if (CanClosePanel && !CanClosePanel(title))
            return false;
        Ref<UIElement> content;
        if (Ref<UIDockNode> node = FindNodeByPanelTitle(title); node && node->TabPanel)
        {
            for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
                if (node->TabPanel->GetTabTitle(i) == title)
                    content = node->TabPanel->GetTabContent(i);
        }
        else if (const Ref<UIWindow> win = FindFloatingWindow(title); win && win->GetContentBox() && !win->GetContentBox()->GetChildren().empty())
        {
            content = win->GetContentBox()->GetChildren().front();
        }
        ClosedPanel hint = RestoreHint(title);
        hint.Content = content;
        if (content && content->GetParent())
            content->GetParent()->RemoveChild(content); // (a floating window's box keeps it otherwise)
        RemovePanel(title);
        if (m_TabsClosable && content)
            m_ClosedPanels[title] = std::move(hint);
        if (OnPanelClosed)
            OnPanelClosed(title);
        return true;
    }

    bool UIDockSpace::ReopenPanel(const std::string& title)
    {
        auto it = m_ClosedPanels.find(title);
        if (it == m_ClosedPanels.end())
            return false;
        const ClosedPanel hint = std::move(it->second);
        m_ClosedPanels.erase(it);
        if (hint.Floating)
        {
            FloatPanel(title, hint.Content, hint.FloatPos, hint.FloatSize, false);
            return true;
        }
        Ref<UIDockNode> target = FindCommonNode(hint.Near);
        if (!target)
            target = m_RootNode;
        if (hint.Zone == UIDockDropZone::Center || !target)
            DockPanel(title, hint.Content, UIDockDropZone::Center, target, 0.5f, hint.TabIndex);
        else
            DockPanel(title, hint.Content, hint.Zone, target, hint.Ratio);
        return true;
    }

    void UIDockSpace::ShowTabMenu(const std::string& title, const UIRect& tabRect)
    {
        UIContext* context = GetContext();
        if (!context)
            return;
        std::vector<UIMenuItem> items;
        UIMenuItem hide{ "Hide Tab" };
        hide.Tooltip = "Closes this panel; the window's Window menu brings it back";
        hide.OnTrigger = [this, title]() { ClosePanel(title); };
        items.push_back(std::move(hide));
        UIMenuPopup::ShowPopupMenu(*context, tabRect, std::move(items));
    }

    bool UIDockSpace::BeginPanelDrag(const std::string& title, UIVec2 pointerPos)
    {
        Ref<UIDockNode> node = FindNodeByPanelTitle(title);
        if (!node || !node->TabPanel || HasFlag(node->Flags, UIDockNodeFlags::NoUndocking))
            return false;
        for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
        {
            if (node->TabPanel->GetTabTitle(i) == title)
            {
                if (node->TabPanel->OnTabDragOut)
                    node->TabPanel->OnTabDragOut(i, pointerPos);
                return true;
            }
        }
        return false;
    }

    Ref<UIDockNode> UIDockSpace::FindNodeByTitleRecursive(const Ref<UIDockNode>& node, const std::string& title) const
    {
        if (!node)
            return nullptr;
        if (node->IsLeaf())
        {
            if (node->TabPanel)
            {
                for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
                {
                    if (node->TabPanel->GetTabTitle(i) == title)
                        return node;
                }
            }
            return nullptr;
        }
        if (auto f = FindNodeByTitleRecursive(node->First, title))
            return f;
        return FindNodeByTitleRecursive(node->Second, title);
    }

    Ref<UIDockNode> UIDockSpace::FindNodeByTabPanel(const Ref<UIDockNode>& node, const UITabPanel* panel) const
    {
        if (!node)
            return nullptr;
        if (node->IsLeaf())
            return node->TabPanel.get() == panel ? node : nullptr;
        if (auto f = FindNodeByTabPanel(node->First, panel))
            return f;
        return FindNodeByTabPanel(node->Second, panel);
    }

    Ref<UIDockNode> UIDockSpace::FindLeafAt(const Ref<UIDockNode>& node, UIVec2 pos) const
    {
        if (!node || !node->Bounds.Contains(pos))
            return nullptr;
        if (node->IsLeaf())
            return node;
        if (auto f = FindLeafAt(node->First, pos))
            return f;
        return FindLeafAt(node->Second, pos);
    }

    UIDockSpace::DropZoneHit UIDockSpace::ComputeDropZone(UIVec2 localPos) const
    {
        DropZoneHit hit{};
        const UIRect& b = GetBounds();
        if (!b.Contains(localPos))
            return hit;

        constexpr float kHalfBtn = 16.0f;
        constexpr float kOffset = 38.0f;
        constexpr float kOuterInset = 24.0f;
        const UIVec2 bc{ (b.Min.x + b.Max.x) * 0.5f, (b.Min.y + b.Max.y) * 0.5f };

        if (!m_RootNode)
        {
            if (CenterBox(bc, kHalfBtn).Contains(localPos))
            {
                hit.Zone = UIDockDropZone::Center;
                hit.PreviewRect = b;
            }
            return hit;
        }

        // Outer viewport edge squares (only trigger inside the square, not the entire edge)
        if (CenterBox({ b.Min.x + kOuterInset, bc.y }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::OuterLeft;
            const float r = ComputeDropRatio(hit.Zone, nullptr, m_ActiveDragTitle);
            hit.PreviewRect = { b.Min, { b.Min.x + b.Width() * r, b.Max.y } };
            return hit;
        }
        if (CenterBox({ b.Max.x - kOuterInset, bc.y }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::OuterRight;
            const float r = ComputeDropRatio(hit.Zone, nullptr, m_ActiveDragTitle);
            hit.PreviewRect = { { b.Max.x - b.Width() * r, b.Min.y }, b.Max };
            return hit;
        }
        if (CenterBox({ bc.x, b.Min.y + kOuterInset }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::OuterTop;
            const float r = ComputeDropRatio(hit.Zone, nullptr, m_ActiveDragTitle);
            hit.PreviewRect = { b.Min, { b.Max.x, b.Min.y + b.Height() * r } };
            return hit;
        }
        if (CenterBox({ bc.x, b.Max.y - kOuterInset }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::OuterBottom;
            const float r = ComputeDropRatio(hit.Zone, nullptr, m_ActiveDragTitle);
            hit.PreviewRect = { { b.Min.x, b.Max.y - b.Height() * r }, b.Max };
            return hit;
        }

        Ref<UIDockNode> leaf = FindLeafAt(m_RootNode, localPos);
        if (!leaf)
            return hit;

        hit.TargetNode = leaf;
        const UIRect& nb = leaf->Bounds;
        const UIVec2 c{ (nb.Min.x + nb.Max.x) * 0.5f, (nb.Min.y + nb.Max.y) * 0.5f };

        const bool allowCenter = !HasFlag(leaf->Flags, UIDockNodeFlags::NoDockingOver);
        if (allowCenter && CenterBox(c, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::Center;
            hit.PreviewRect = nb;
        }
        else if (allowCenter && leaf->TabPanel && leaf->TabPanel->GetTabBar() &&
                 leaf->TabPanel->GetTabBar()->Visible &&
                 leaf->TabPanel->GetTabBar()->GetBounds().Contains(localPos))
        {
            hit.Zone = UIDockDropZone::Center;
            hit.IsTabBarDrop = true;
            hit.InsertTabIndex = leaf->TabPanel->ComputeTabInsertIndex(localPos.x, hit.TabInsertX);
            hit.PreviewRect = leaf->TabPanel->GetTabBar()->GetBounds();
        }
        else if (CenterBox({ c.x - kOffset, c.y }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::Left;
            const float r = ComputeDropRatio(hit.Zone, leaf.get(), m_ActiveDragTitle);
            hit.PreviewRect = { nb.Min, { nb.Min.x + nb.Width() * r, nb.Max.y } };
        }
        else if (CenterBox({ c.x + kOffset, c.y }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::Right;
            const float r = ComputeDropRatio(hit.Zone, leaf.get(), m_ActiveDragTitle);
            hit.PreviewRect = { { nb.Max.x - nb.Width() * r, nb.Min.y }, nb.Max };
        }
        else if (CenterBox({ c.x, c.y - kOffset }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::Top;
            const float r = ComputeDropRatio(hit.Zone, leaf.get(), m_ActiveDragTitle);
            hit.PreviewRect = { nb.Min, { nb.Max.x, nb.Min.y + nb.Height() * r } };
        }
        else if (CenterBox({ c.x, c.y + kOffset }, kHalfBtn).Contains(localPos))
        {
            hit.Zone = UIDockDropZone::Bottom;
            const float r = ComputeDropRatio(hit.Zone, leaf.get(), m_ActiveDragTitle);
            hit.PreviewRect = { { nb.Min.x, nb.Max.y - nb.Height() * r }, nb.Max };
        }

        return hit;
    }

    float UIDockSpace::ComputeDropRatio(UIDockDropZone zone, const UIDockNode* target, const std::string& title, UIElement* content) const
    {
        const bool isOuter = (zone == UIDockDropZone::OuterLeft || zone == UIDockDropZone::OuterRight ||
                              zone == UIDockDropZone::OuterTop || zone == UIDockDropZone::OuterBottom);
        const UIRect& targetRect = (!isOuter && target && target->Bounds.Width() > 1.0f && target->Bounds.Height() > 1.0f)
            ? target->Bounds
            : GetBounds();

        UIVec2 desired{ 0.0f, 0.0f };
        if (!title.empty())
        {
            if (auto it = m_PreferredPanelSizes.find(title); it != m_PreferredPanelSizes.end())
                desired = it->second;
        }
        if (desired.x <= 1.0f && desired.y <= 1.0f)
            desired = m_ActiveDragDesiredSize;
        if (desired.x <= 1.0f && desired.y <= 1.0f && content)
            desired = content->Measure();

        const UIDockNodeFlags flags = (!title.empty() && m_PanelFlags.contains(title))
            ? m_PanelFlags.at(title)
            : UIDockNodeFlags::None;
        const bool isCompactBar = HasFlag(flags, UIDockNodeFlags::NoTabBar) || (desired.y > 1.0f && desired.y < 80.0f);

        if (zone == UIDockDropZone::Left || zone == UIDockDropZone::Right ||
            zone == UIDockDropZone::OuterLeft || zone == UIDockDropZone::OuterRight)
        {
            const float wantW = std::max(desired.x > 1.0f ? desired.x : 250.0f, 160.0f);
            return std::clamp(wantW / std::max(targetRect.Width(), 1.0f), 0.08f, 0.42f);
        }

        if (zone == UIDockDropZone::Top || zone == UIDockDropZone::Bottom ||
            zone == UIDockDropZone::OuterTop || zone == UIDockDropZone::OuterBottom)
        {
            float wantH = desired.y > 1.0f ? desired.y : (isCompactBar ? 40.0f : 220.0f);
            if (isCompactBar)
                wantH = std::clamp(wantH, 32.0f, 72.0f);
            else
                wantH = std::max(wantH, 140.0f);
            return std::clamp(wantH / std::max(targetRect.Height(), 1.0f), 0.025f, isCompactBar ? 0.14f : 0.42f);
        }

        return 0.5f;
    }

    void UIDockSpace::UpdateDockPreview(UIVec2 localPos)
    {
        m_ExternalDragActive = true;
        const DropZoneHit hit = ComputeDropZone(localPos);
        m_HoverDropZone = hit.Zone;
        m_HoverTargetNode = hit.TargetNode;
        m_HoverPreviewRect = hit.PreviewRect;
        m_HoverIsTabBarDrop = hit.IsTabBarDrop;
        m_HoverInsertTabIndex = hit.InsertTabIndex;
        m_HoverTabInsertX = hit.TabInsertX;
    }

    void UIDockSpace::ClearDockPreview()
    {
        m_ExternalDragActive = false;
        m_HoverDropZone = UIDockDropZone::None;
        m_HoverTargetNode = nullptr;
        m_HoverPreviewRect = {};
        m_HoverIsTabBarDrop = false;
        m_HoverInsertTabIndex = SIZE_MAX;
        m_HoverTabInsertX = 0.0f;
    }

    bool UIDockSpace::CommitDockDrop(const std::string& title, const Ref<UIElement>& content)
    {
        const UIDockDropZone zone = m_HoverDropZone;
        Ref<UIDockNode> target = m_HoverTargetNode;
        const size_t insertTabIdx = m_HoverInsertTabIndex;
        ClearDockPreview();

        if (zone == UIDockDropZone::None)
            return false;

        const float ratio = ComputeDropRatio(zone, target.get(), title, content.get());
        DockPanel(title, content, zone, target, ratio, insertTabIdx);
        return true;
    }

    UIDockNode* UIDockSpace::HitTestSplitter(UIDockNode* node, UIVec2 pos) const
    {
        if (!node || node->IsLeaf())
            return nullptr;

        UIRect hitRect = node->SplitterRect;
        if (node->SplitDir == UIDockSplitDir::Horizontal)
        {
            hitRect.Min.x -= kSplitterHitHalfExtent;
            hitRect.Max.x += kSplitterHitHalfExtent;
        }
        else if (node->SplitDir == UIDockSplitDir::Vertical)
        {
            hitRect.Min.y -= kSplitterHitHalfExtent;
            hitRect.Max.y += kSplitterHitHalfExtent;
        }

        if (hitRect.Contains(pos))
            return node;

        if (auto* f = HitTestSplitter(node->First.get(), pos))
            return f;
        return HitTestSplitter(node->Second.get(), pos);
    }

    UIElement* UIDockSpace::HitTest(const UIVec2& pos)
    {
        if (!Visible || HitTestMode == UIHitTestMode::None)
            return nullptr;
        if (!GetBounds().Contains(pos))
            return nullptr;

        // Floating windows sit above docked splitters and panels.
        if (m_FloatHost)
        {
            if (UIElement* hit = m_FloatHost->HitTest(pos))
                return hit;
        }

        // Window-edge splitters straddle adjacent docked panels, so claim them before child content.
        if (HitTestSplitter(m_RootNode.get(), pos))
            return this;

        if (m_DockHost)
        {
            if (UIElement* hit = m_DockHost->HitTest(pos))
                return hit;
        }

        return HitTestMode == UIHitTestMode::Self ? this : nullptr;
    }

    UICursorShape UIDockSpace::GetCursorShape(const UIVec2& pos) const
    {
        const UIDockNode* node = m_DraggingSplitter ? m_DraggingSplitter : HitTestSplitter(m_RootNode.get(), pos);
        if (!node)
            return UICursorShape::Default;
        return (node->SplitDir == UIDockSplitDir::Horizontal)
            ? UICursorShape::ResizeEW
            : UICursorShape::ResizeNS;
    }

    bool UIDockSpace::OnPointerLeave(const UIPointerEvent&)
    {
        m_HoveredSplitter = nullptr;
        return false;
    }

    bool UIDockSpace::OnPointerDown(const UIPointerEvent& e)
    {
        if (e.Button != 1 || !IsEnabled())
            return false;

        if (auto* split = HitTestSplitter(m_RootNode.get(), e.Position))
        {
            m_DraggingSplitter = split;
            m_HoveredSplitter = split;
            return true;
        }
        return false;
    }

    bool UIDockSpace::OnPointerMove(const UIPointerEvent& e)
    {
        if (m_DraggingSplitter)
        {
            const UIRect& b = m_DraggingSplitter->Bounds;
            if (m_DraggingSplitter->SplitDir == UIDockSplitDir::Horizontal)
            {
                const float w = std::max(1.0f, b.Width() - SplitterThickness());
                const float minFirst = NodeMinExtent(m_DraggingSplitter->First.get(), true);
                const float minSecond = NodeMinExtent(m_DraggingSplitter->Second.get(), true);
                const float r = (e.Position.x - b.Min.x) / w;
                if (minFirst + minSecond <= w)
                    m_DraggingSplitter->SplitRatio = std::clamp(r, minFirst / w, 1.0f - minSecond / w);
            }
            else if (m_DraggingSplitter->SplitDir == UIDockSplitDir::Vertical)
            {
                const float h = std::max(1.0f, b.Height() - SplitterThickness());
                const float minFirst = NodeMinExtent(m_DraggingSplitter->First.get(), false);
                const float minSecond = NodeMinExtent(m_DraggingSplitter->Second.get(), false);
                const float r = (e.Position.y - b.Min.y) / h;
                if (minFirst + minSecond <= h)
                    m_DraggingSplitter->SplitRatio = std::clamp(r, minFirst / h, 1.0f - minSecond / h);
            }
            return true;
        }

        m_HoveredSplitter = HitTestSplitter(m_RootNode.get(), e.Position);
        return m_HoveredSplitter != nullptr;
    }

    bool UIDockSpace::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == 1 && m_DraggingSplitter)
        {
            m_DraggingSplitter = nullptr;
            m_HoveredSplitter = HitTestSplitter(m_RootNode.get(), e.Position);
            MarkLayoutDirty();
            return true;
        }
        return false;
    }

    UIVec2 UIDockSpace::ComputeDesiredSize()
    {
        for (const auto& child : GetChildren())
            child->Measure();
        return FixedSize;
    }

    float UIDockSpace::NodeMinExtent(const UIDockNode* node, bool horizontal) const
    {
        if (!node)
            return 0.0f;
        if (node->IsLeaf())
        {
            float least = kMinNodeExtent;
            if (const UITabPanel* tabs = node->TabPanel.get())
            {
                float content = 0.0f;
                for (size_t i = 0; i < tabs->GetTabCount(); ++i)
                    if (Ref<UIElement> element = tabs->GetTabContent(i))
                    {
                        const UIVec2 min = element->LayoutMinSize();
                        content = std::max(content, horizontal ? min.x : min.y);
                    }
                if (content > 0.0f)
                {
                    // (plus what the tab panel puts around its content: its padding and the content host's, and the tab bar)
                    const UIThickness& pad = tabs->Padding;
                    const UIThickness& host = tabs->GetContentHost()->Padding;
                    content += horizontal ? pad.Left + pad.Right + host.Left + host.Right
                                          : pad.Top + pad.Bottom + host.Top + host.Bottom + tabs->GetTabBar()->GetDesiredSize().y;
                    least = std::max(least, content);
                }
            }
            return least;
        }
        const float first = NodeMinExtent(node->First.get(), horizontal);
        const float second = NodeMinExtent(node->Second.get(), horizontal);
        const bool along = (node->SplitDir == UIDockSplitDir::Horizontal) == horizontal;
        return along ? first + second + SplitterThickness() : std::max(first, second);
    }

    float UIDockSpace::SplitFirstExtent(const UIDockNode* node, float avail, bool horizontal) const
    {
        const float minFirst = NodeMinExtent(node->First.get(), horizontal);
        const float minSecond = NodeMinExtent(node->Second.get(), horizontal);
        if (minFirst + minSecond > avail)
            return std::floor(avail * minFirst / std::max(1.0f, minFirst + minSecond));
        return std::floor(std::clamp(avail * node->SplitRatio, minFirst, avail - minSecond));
    }

    void UIDockSpace::ArrangeNode(const Ref<UIDockNode>& node, const UIRect& rect)
    {
        if (!node)
            return;
        node->Bounds = rect;

        if (node->IsLeaf())
        {
            node->SplitterRect = {};
            if (node->TabPanel)
                node->TabPanel->Arrange(rect);
            return;
        }

        if (node->SplitDir == UIDockSplitDir::Horizontal)
        {
            const float avail = std::max(0.0f, rect.Width() - SplitterThickness());
            const float firstW = SplitFirstExtent(node.get(), avail, true);
            const float splitX = rect.Min.x + firstW;

            node->SplitterRect = {
                { splitX, rect.Min.y },
                { splitX + SplitterThickness(), rect.Max.y }
            };
            ArrangeNode(node->First, { rect.Min, { splitX, rect.Max.y } });
            ArrangeNode(node->Second, { { splitX + SplitterThickness(), rect.Min.y }, rect.Max });
        }
        else
        {
            const float avail = std::max(0.0f, rect.Height() - SplitterThickness());
            const float firstH = SplitFirstExtent(node.get(), avail, false);
            const float splitY = rect.Min.y + firstH;

            node->SplitterRect = {
                { rect.Min.x, splitY },
                { rect.Max.x, splitY + SplitterThickness() }
            };
            ArrangeNode(node->First, { rect.Min, { rect.Max.x, splitY } });
            ArrangeNode(node->Second, { { rect.Min.x, splitY + SplitterThickness() }, rect.Max });
        }
    }

    void UIDockSpace::ArrangeChildren(const UIRect& contentRect)
    {
        if (m_DockHost)
            m_DockHost->Arrange(contentRect); // (the docked panels in their nodes: UIDockHostElement)
        else if (m_RootNode)
            ArrangeNode(m_RootNode, contentRect);
        if (m_SplitterHost)
            m_SplitterHost->Arrange(contentRect);
        if (m_FloatHost)
        {
            // Keep every floating window's titlebar reachable inside the dock space (never stuck behind the MenuBar or off-screen).
            if (contentRect.Width() > 1.0f && contentRect.Height() > 1.0f)
            {
                for (const auto& win : m_FloatingWindows)
                {
                    if (!win)
                        continue;
                    const float w = std::max(win->FixedSize.x, win->MinSize.x);
                    const float minLeft = -(w - 64.0f);
                    const float maxLeft = std::max(0.0f, contentRect.Width() - 64.0f);
                    const float maxTop = std::max(0.0f, contentRect.Height() - 32.0f);
                    win->AnchorOffsets.Left = std::clamp(win->AnchorOffsets.Left, minLeft, maxLeft);
                    win->AnchorOffsets.Top = std::clamp(win->AnchorOffsets.Top, 0.0f, maxTop);
                }
            }
            m_FloatHost->Arrange(contentRect);
        }
        if (m_OverlayHost)
            m_OverlayHost->Arrange(contentRect);
    }

    void UIDockSpace::PaintSplitters(UIDrawList& drawList, const UITheme& theme, const UIDockNode* node) const
    {
        if (!node || node->IsLeaf())
            return;

        const bool highlighted = (m_DraggingSplitter == node || m_HoveredSplitter == node);
        UIVec2 rMin = node->SplitterRect.Min;
        UIVec2 rMax = node->SplitterRect.Max;
        if (SplitterThickness() > 1.0f)
        {
            // Draw a subtle 1px $Border hairline at rest so every resizable split is clearly defined,
            // expanding to a 2px $Accent line on hover/drag.
            const UIColor lineColor = highlighted
                ? theme.GetToken("Accent", { 0.95f, 0.96f, 0.98f, 1.0f })
                : theme.GetToken("Border", { 0.23f, 0.26f, 0.31f, 1.0f });
            const float halfThick = highlighted ? 1.0f : 0.5f;
            if (node->SplitDir == UIDockSplitDir::Horizontal)
            {
                const float c = (rMin.x + rMax.x) * 0.5f;
                drawList.AddRoundedRect({ c - halfThick, rMin.y }, { c + halfThick, rMax.y }, lineColor);
            }
            else if (node->SplitDir == UIDockSplitDir::Vertical)
            {
                const float c = (rMin.y + rMax.y) * 0.5f;
                drawList.AddRoundedRect({ rMin.x, c - halfThick }, { rMax.x, c + halfThick }, lineColor);
            }
            PaintSplitters(drawList, theme, node->First.get());
            PaintSplitters(drawList, theme, node->Second.get());
            return;
        }
        if (highlighted)
        {
            // Expand 1px seam to a 2px accent highlight on hover/drag for clear ImGui-style feedback.
            if (node->SplitDir == UIDockSplitDir::Horizontal)
            {
                rMin.x -= 0.5f;
                rMax.x += 0.5f;
            }
            else if (node->SplitDir == UIDockSplitDir::Vertical)
            {
                rMin.y -= 0.5f;
                rMax.y += 0.5f;
            }
        }
        const UIColor color = highlighted
            ? theme.GetToken("Accent", { 0.259f, 0.529f, 0.961f, 0.95f })
            : theme.GetToken("Border", { 0.204f, 0.216f, 0.255f, 1.0f });
        drawList.AddRoundedRect(rMin, rMax, color);

        PaintSplitters(drawList, theme, node->First.get());
        PaintSplitters(drawList, theme, node->Second.get());
    }

    void UIDockSpace::PaintDockOverlay(UIDrawList& drawList, const UITheme& theme) const
    {
        if (!m_ExternalDragActive)
            return;

        const UIColor accent = theme.GetToken("Accent", { 0.259f, 0.529f, 0.961f, 1.0f });
        const UIColor accentHover = theme.GetToken("AccentHover", { 0.349f, 0.592f, 0.976f, 1.0f });
        const UIColor surface1 = theme.GetToken("Surface1", { 0.141f, 0.149f, 0.173f, 0.96f });
        const UIColor border = theme.GetToken("Border", { 0.204f, 0.216f, 0.255f, 1.0f });

        if (m_HoverDropZone != UIDockDropZone::None && m_HoverPreviewRect.Width() > 1.0f && m_HoverPreviewRect.Height() > 1.0f)
        {
            drawList.AddRoundedRect(
                m_HoverPreviewRect.Min,
                m_HoverPreviewRect.Max,
                { accent.r, accent.g, accent.b, m_HoverIsTabBarDrop ? 0.20f : 0.28f },
                { 4.0f, 4.0f, 4.0f, 4.0f },
                m_HoverIsTabBarDrop ? 1.5f : 2.0f,
                { accentHover.r, accentHover.g, accentHover.b, 0.95f }
            );
            if (m_HoverIsTabBarDrop)
            {
                drawList.AddRoundedRect(
                    { m_HoverTabInsertX - 1.5f, m_HoverPreviewRect.Min.y + 3.0f },
                    { m_HoverTabInsertX + 1.5f, m_HoverPreviewRect.Max.y - 3.0f },
                    accentHover,
                    { 1.5f, 1.5f, 1.5f, 1.5f }
                );
            }
        }

        // Draw 5-way compass on hovered leaf (or center of dockspace if empty)
        const UIRect& b = GetBounds();
        const UIRect targetRect = m_HoverTargetNode ? m_HoverTargetNode->Bounds : b;
        const UIVec2 c{ (targetRect.Min.x + targetRect.Max.x) * 0.5f, (targetRect.Min.y + targetRect.Max.y) * 0.5f };
        const UIVec2 bc{ (b.Min.x + b.Max.x) * 0.5f, (b.Min.y + b.Max.y) * 0.5f };
        constexpr float kHalfBtn = 16.0f;
        constexpr float kOffset = 38.0f;
        constexpr float kOuterInset = 24.0f;

        auto drawZoneBtn = [&](UIVec2 pos, UIDockDropZone z)
        {
            const bool active = (m_HoverDropZone == z);
            const UIRect r = CenterBox(pos, kHalfBtn);
            drawList.AddRoundedRect(
                r.Min,
                r.Max,
                active ? UIColor{ accent.r, accent.g, accent.b, 0.95f } : UIColor{ surface1.r, surface1.g, surface1.b, 0.94f },
                { 4.0f, 4.0f, 4.0f, 4.0f },
                1.5f,
                active ? accentHover : border
            );

            // Inner directional glyph so each dock square clearly shows placement
            const UIColor glyphCol = active ? theme.GetToken("OnAccent", { 1.0f, 1.0f, 1.0f, 0.95f }) : theme.GetToken("TextMuted", { 0.60f, 0.63f, 0.68f, 0.80f });
            const UIRect inner = { { r.Min.x + 5.0f, r.Min.y + 5.0f }, { r.Max.x - 5.0f, r.Max.y - 5.0f } };
            UIRect g = inner;
            if (z == UIDockDropZone::Left || z == UIDockDropZone::OuterLeft)
                g.Max.x = inner.Min.x + inner.Width() * 0.45f;
            else if (z == UIDockDropZone::Right || z == UIDockDropZone::OuterRight)
                g.Min.x = inner.Max.x - inner.Width() * 0.45f;
            else if (z == UIDockDropZone::Top || z == UIDockDropZone::OuterTop)
                g.Max.y = inner.Min.y + inner.Height() * 0.45f;
            else if (z == UIDockDropZone::Bottom || z == UIDockDropZone::OuterBottom)
                g.Min.y = inner.Max.y - inner.Height() * 0.45f;
            drawList.AddRoundedRect(g.Min, g.Max, glyphCol, { 2.0f, 2.0f, 2.0f, 2.0f });
        };

        if (!m_RootNode)
        {
            drawZoneBtn(bc, UIDockDropZone::Center);
            return;
        }

        if (m_HoverTargetNode)
        {
            if (!HasFlag(m_HoverTargetNode->Flags, UIDockNodeFlags::NoDockingOver))
                drawZoneBtn(c, UIDockDropZone::Center);
            drawZoneBtn({ c.x - kOffset, c.y }, UIDockDropZone::Left);
            drawZoneBtn({ c.x + kOffset, c.y }, UIDockDropZone::Right);
            drawZoneBtn({ c.x, c.y - kOffset }, UIDockDropZone::Top);
            drawZoneBtn({ c.x, c.y + kOffset }, UIDockDropZone::Bottom);
        }

        drawZoneBtn({ b.Min.x + kOuterInset, bc.y }, UIDockDropZone::OuterLeft);
        drawZoneBtn({ b.Max.x - kOuterInset, bc.y }, UIDockDropZone::OuterRight);
        drawZoneBtn({ bc.x, b.Min.y + kOuterInset }, UIDockDropZone::OuterTop);
        drawZoneBtn({ bc.x, b.Max.y - kOuterInset }, UIDockDropZone::OuterBottom);
    }

    void UIDockSpace::PaintSplittersOverlay(UIDrawList& drawList, const UITheme& theme) const
    {
        PaintSplitters(drawList, theme, m_RootNode.get());
    }

    void UIDockSpace::PaintOverlay(UIDrawList& drawList, const UITheme& theme) const
    {
        PaintDockOverlay(drawList, theme);
    }

    void UIDockSpace::ClearPanels()
    {
        m_RootNode = nullptr;
        m_ClosedPanels.clear();
        m_FloatingWindows.clear();
        m_DraggingSplitter = nullptr;
        m_HoveredSplitter = nullptr;
        ClearDockPreview();
        if (m_DockHost)
            m_DockHost->ClearChildren();
        if (m_FloatHost)
            m_FloatHost->ClearChildren();
    }

    namespace
    {
        void SerializeDockNode(YAML::Emitter& out, const UIDockNode* node)
        {
            if (!node)
                return;

            out << YAML::BeginMap;
            if (node->IsLeaf())
            {
                out << YAML::Key << "type" << YAML::Value << "leaf";
                out << YAML::Key << "flags" << YAML::Value << static_cast<uint32_t>(node->Flags);
                out << YAML::Key << "active_tab" << YAML::Value
                    << (node->TabPanel ? node->TabPanel->GetActiveTab() : 0);
                out << YAML::Key << "tabs" << YAML::Value << YAML::BeginSeq;
                if (node->TabPanel)
                {
                    for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
                        out << node->TabPanel->GetTabTitle(i);
                }
                out << YAML::EndSeq;
            }
            else
            {
                out << YAML::Key << "type" << YAML::Value << "split";
                out << YAML::Key << "dir" << YAML::Value
                    << (node->SplitDir == UIDockSplitDir::Horizontal ? "horizontal" : "vertical");
                out << YAML::Key << "ratio" << YAML::Value << node->SplitRatio;
                out << YAML::Key << "first" << YAML::Value;
                SerializeDockNode(out, node->First.get());
                out << YAML::Key << "second" << YAML::Value;
                SerializeDockNode(out, node->Second.get());
            }
            out << YAML::EndMap;
        }

        struct SavedPanelInfo
        {
            Ref<UIElement> Content;
            UIDockNodeFlags Flags = UIDockNodeFlags::None;
        };

        void CollectDockPanels(
            const UIDockNode* node,
            std::unordered_map<std::string, SavedPanelInfo>& outMap,
            std::vector<std::string>& outOrder)
        {
            if (!node)
                return;
            if (node->IsLeaf() && node->TabPanel)
            {
                for (size_t i = 0; i < node->TabPanel->GetTabCount(); ++i)
                {
                    const std::string& title = node->TabPanel->GetTabTitle(i);
                    if (!outMap.contains(title))
                        outOrder.push_back(title);
                    outMap[title] = { node->TabPanel->GetTabContent(i), node->Flags };
                }
                return;
            }
            CollectDockPanels(node->First.get(), outMap, outOrder);
            CollectDockPanels(node->Second.get(), outMap, outOrder);
        }
    }

    bool UIDockSpace::SaveLayout(const std::filesystem::path& path) const
    {
        try
        {
            if (path.has_parent_path())
                std::filesystem::create_directories(path.parent_path());

            YAML::Emitter out;
            out << YAML::BeginMap;
            out << YAML::Key << "version" << YAML::Value << 2;
            if (m_RootNode)
            {
                out << YAML::Key << "root" << YAML::Value;
                SerializeDockNode(out, m_RootNode.get());
            }
            out << YAML::Key << "floating" << YAML::Value << YAML::BeginSeq;
            for (const auto& win : m_FloatingWindows)
            {
                if (!win)
                    continue;
                out << YAML::BeginMap;
                out << YAML::Key << "title" << YAML::Value << win->GetTitle();
                out << YAML::Key << "x" << YAML::Value << win->AnchorOffsets.Left;
                out << YAML::Key << "y" << YAML::Value << win->AnchorOffsets.Top;
                out << YAML::Key << "w" << YAML::Value << win->FixedSize.x;
                out << YAML::Key << "h" << YAML::Value << win->FixedSize.y;
                out << YAML::EndMap;
            }
            out << YAML::EndSeq;
            if (!m_ClosedPanels.empty())
            {
                out << YAML::Key << "closed" << YAML::Value << YAML::BeginSeq;
                for (const auto& [title, hint] : m_ClosedPanels)
                {
                    out << YAML::BeginMap;
                    out << YAML::Key << "title" << YAML::Value << title;
                    if (hint.Floating)
                    {
                        out << YAML::Key << "floating" << YAML::Value << true;
                        out << YAML::Key << "x" << YAML::Value << hint.FloatPos.x;
                        out << YAML::Key << "y" << YAML::Value << hint.FloatPos.y;
                        out << YAML::Key << "w" << YAML::Value << hint.FloatSize.x;
                        out << YAML::Key << "h" << YAML::Value << hint.FloatSize.y;
                    }
                    else
                    {
                        out << YAML::Key << "zone" << YAML::Value << static_cast<int>(hint.Zone);
                        out << YAML::Key << "ratio" << YAML::Value << hint.Ratio;
                        if (hint.TabIndex != SIZE_MAX)
                            out << YAML::Key << "tab_index" << YAML::Value << hint.TabIndex;
                        out << YAML::Key << "near" << YAML::Value << YAML::Flow << hint.Near;
                    }
                    out << YAML::EndMap;
                }
                out << YAML::EndSeq;
            }
            out << YAML::EndMap;

            std::ofstream stream(path, std::ios::trunc);
            if (!stream.is_open())
                return false;
            stream << out.c_str();
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    bool UIDockSpace::LoadLayout(const std::filesystem::path& path)
    {
        std::ifstream stream(path);
        if (!stream.is_open())
            return false;

        try
        {
            std::stringstream ss;
            ss << stream.rdbuf();
            YAML::Node doc = YAML::Load(ss.str());
            if (!doc || !doc.IsMap() || doc["version"].as<int>(0) != 2)
                return false;

            std::unordered_map<std::string, SavedPanelInfo> panels;
            std::vector<std::string> panelOrder;
            CollectDockPanels(m_RootNode.get(), panels, panelOrder);

            for (const auto& win : m_FloatingWindows)
            {
                if (!win || !win->GetContentBox() || win->GetContentBox()->GetChildren().empty())
                    continue;
                const std::string& title = win->GetTitle();
                if (!panels.contains(title))
                    panelOrder.push_back(title);
                panels[title] = { win->GetContentBox()->GetChildren().front(), UIDockNodeFlags::None };
            }

            for (const auto& [title, hint] : m_ClosedPanels)
            {
                if (!hint.Content || panels.contains(title))
                    continue;
                panelOrder.push_back(title);
                panels[title] = { hint.Content, UIDockNodeFlags::None };
            }

            if (panels.empty())
                return false;

            std::unordered_map<std::string, bool> consumed;
            std::function<Ref<UIDockNode>(const YAML::Node&)> buildNode = [&](const YAML::Node& yaml) -> Ref<UIDockNode>
            {
                if (!yaml || !yaml.IsMap())
                    return nullptr;

                const std::string type = yaml["type"].as<std::string>("");
                if (type == "leaf")
                {
                    Ref<UIDockNode> leaf(new UIDockNode());
                    leaf->Flags = static_cast<UIDockNodeFlags>(yaml["flags"].as<uint32_t>(0));
                    leaf->TabPanel = CreateLeafTabPanel();

                    if (const YAML::Node tabs = yaml["tabs"]; tabs && tabs.IsSequence())
                    {
                        for (const auto& t : tabs)
                        {
                            const std::string title = t.as<std::string>("");
                            auto it = panels.find(title);
                            if (it != panels.end() && !consumed[title])
                            {
                                consumed[title] = true;
                                leaf->TabPanel->AddTab(title, it->second.Content);
                                leaf->Flags = leaf->Flags | it->second.Flags;
                                if (auto pit = m_PanelFlags.find(title); pit != m_PanelFlags.end())
                                    leaf->Flags = leaf->Flags | pit->second;
                            }
                        }
                    }

                    if (leaf->TabPanel->GetTabCount() == 0)
                    {
                        m_DockHost->RemoveChild(leaf->TabPanel);
                        return nullptr;
                    }

                    if (HasFlag(leaf->Flags, UIDockNodeFlags::NoTabBar))
                    {
                        leaf->TabPanel->SetTabBarVisible(false);
                        leaf->TabPanel->SetShowUndockCornerHandle(!HasFlag(leaf->Flags, UIDockNodeFlags::NoUndocking));
                        leaf->TabPanel->GetContentHost()->Padding = UIThickness::All(0.0f);
                    }

                    const size_t activeTab = yaml["active_tab"].as<size_t>(0);
                    leaf->TabPanel->SetActiveTab(std::min(activeTab, leaf->TabPanel->GetTabCount() - 1));
                    return leaf;
                }

                if (type == "split")
                {
                    Ref<UIDockNode> first = buildNode(yaml["first"]);
                    Ref<UIDockNode> second = buildNode(yaml["second"]);
                    if (!first)
                        return second;
                    if (!second)
                        return first;

                    Ref<UIDockNode> split(new UIDockNode());
                    const std::string dir = yaml["dir"].as<std::string>("horizontal");
                    split->SplitDir = (dir == "vertical") ? UIDockSplitDir::Vertical : UIDockSplitDir::Horizontal;
                    split->SplitRatio = std::clamp(yaml["ratio"].as<float>(0.5f), 0.025f, 0.975f);
                    split->First = first;
                    split->Second = second;
                    return split;
                }

                return nullptr;
            };

            ClearPanels();
            if (doc["root"])
                m_RootNode = buildNode(doc["root"]);

            if (const YAML::Node floating = doc["floating"]; floating && floating.IsSequence())
            {
                for (const auto& fw : floating)
                {
                    const std::string title = fw["title"].as<std::string>("");
                    auto it = panels.find(title);
                    if (it == panels.end() || consumed[title])
                        continue;
                    consumed[title] = true;
                    FloatPanel(
                        title,
                        it->second.Content,
                        { std::max(0.0f, fw["x"].as<float>(160.0f)), std::max(0.0f, fw["y"].as<float>(120.0f)) },
                        { fw["w"].as<float>(440.0f), fw["h"].as<float>(320.0f) },
                        false
                    );
                }
            }

            // Panels closed when the layout was saved: kept closed, with where they were.
            if (const YAML::Node closed = doc["closed"]; m_TabsClosable && closed && closed.IsSequence())
            {
                for (const auto& entry : closed)
                {
                    const std::string title = entry["title"].as<std::string>("");
                    auto it = panels.find(title);
                    if (it == panels.end() || consumed[title])
                        continue;
                    consumed[title] = true;
                    ClosedPanel hint;
                    hint.Content = it->second.Content;
                    hint.Floating = entry["floating"].as<bool>(false);
                    hint.FloatPos = { entry["x"].as<float>(160.0f), entry["y"].as<float>(120.0f) };
                    hint.FloatSize = { entry["w"].as<float>(440.0f), entry["h"].as<float>(320.0f) };
                    const int zone = entry["zone"].as<int>(static_cast<int>(UIDockDropZone::Center));
                    hint.Zone = (zone >= static_cast<int>(UIDockDropZone::Center) && zone <= static_cast<int>(UIDockDropZone::Bottom))
                        ? static_cast<UIDockDropZone>(zone) : UIDockDropZone::Center;
                    hint.Ratio = std::clamp(entry["ratio"].as<float>(0.5f), 0.05f, 0.95f);
                    hint.TabIndex = entry["tab_index"] ? entry["tab_index"].as<size_t>(SIZE_MAX) : SIZE_MAX;
                    if (const YAML::Node near = entry["near"]; near && near.IsSequence())
                        for (const auto& n : near)
                            hint.Near.push_back(n.as<std::string>(""));
                    m_ClosedPanels[title] = std::move(hint);
                }
            }

            // Re-dock any newly added panels not present in the saved layout.
            for (const std::string& title : panelOrder)
            {
                if (consumed[title])
                    continue;
                const auto& info = panels[title];
                AddPanel(title, info.Content, UIDockDropZone::Center, {}, 0.5f, info.Flags);
            }

            CompactTree();
            return m_RootNode != nullptr || !m_FloatingWindows.empty();
        }
        catch (...)
        {
            return false;
        }
    }

    void UIDockSpace::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
    }

    void UIDockSpace::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(m_RootNode, m_DockHost, m_SplitterHost, m_FloatHost, m_OverlayHost, m_FloatingWindows, m_ActiveDragTitle, m_ActiveDragDesiredSize,
          static_cast<const void*>(m_DraggingSplitter), static_cast<const void*>(m_HoveredSplitter), m_ExternalDragActive, m_HoverDropZone,
          m_HoverTargetNode, m_HoverPreviewRect, m_HoverIsTabBarDrop, m_HoverInsertTabIndex, m_HoverTabInsertX, static_cast<const void*>(m_Context),
          static_cast<const void*>(m_ViewportManager), m_TabsClosable, m_ClosedPanels.size());
        uint64_t flags = 0, sizes = 0; // (order-independent: the maps' iteration order is not their content)
        for (const auto& [title, flag] : m_PanelFlags)
        {
            UIStateHasher entry;
            entry(title, flag);
            flags += entry.Value();
        }
        for (const auto& [title, size] : m_PreferredPanelSizes)
        {
            UIStateHasher entry;
            entry(title, size);
            sizes += entry.Value();
        }
        uint64_t badges = 0;
        for (const auto& [title, badge] : m_PanelBadges)
        {
            UIStateHasher entry;
            entry(title, badge);
            badges += entry.Value();
        }
        h(m_PanelFlags.size(), flags, m_PreferredPanelSizes.size(), sizes, m_PanelBadges.size(), badges);
        // The dock tree (the splitters and drop previews are painted from it).
        std::vector<const UIDockNode*> stack{ m_RootNode.get() };
        while (!stack.empty())
        {
            const UIDockNode* node = stack.back();
            stack.pop_back();
            h(static_cast<const void*>(node));
            if (!node)
                continue;
            h(node->SplitDir, node->Flags, node->SplitRatio, node->Bounds, node->SplitterRect, node->TabPanel);
            stack.push_back(node->First.get());
            stack.push_back(node->Second.get());
        }
    }
}

#pragma once

#include <filesystem>
#include <map>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    class UIAnchorBox;
    class UIContext;
    class UITabPanel;
    class UIViewportManager;
    class UIWindow;

    enum class UIDockDropZone : uint8_t
    {
        None = 0,
        Center,
        Left,
        Right,
        Top,
        Bottom,
        OuterLeft,
        OuterRight,
        OuterTop,
        OuterBottom
    };

    enum class UIDockSplitDir : uint8_t
    {
        None = 0,
        Horizontal, // First (left) | Second (right)
        Vertical    // First (top)  | Second (bottom)
    };

    enum class UIDockNodeFlags : uint32_t
    {
        None          = 0,
        NoUndocking   = 1 << 0, // Cannot be dragged out / detached
        NoTabBar      = 1 << 1, // Hides the tab bar (e.g. permanent central viewport)
        NoDockingOver = 1 << 2, // Other panels cannot tab-dock into Center (only split around it)
        CentralNode   = NoUndocking | NoTabBar | NoDockingOver
    };

    inline UIDockNodeFlags operator|(UIDockNodeFlags a, UIDockNodeFlags b)
    {
        return static_cast<UIDockNodeFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline bool HasFlag(UIDockNodeFlags flags, UIDockNodeFlags test)
    {
        return (static_cast<uint32_t>(flags) & static_cast<uint32_t>(test)) != 0;
    }

    struct UIDockNode : public RefCounted
    {
        UIDockSplitDir SplitDir = UIDockSplitDir::None;
        UIDockNodeFlags Flags = UIDockNodeFlags::None;
        float SplitRatio = 0.5f;
        UIRect Bounds{};
        UIRect SplitterRect{};

        Ref<UIDockNode> First;
        Ref<UIDockNode> Second;
        Ref<UITabPanel> TabPanel;

        bool IsLeaf() const { return SplitDir == UIDockSplitDir::None; }
    };

    // IDE-style recursive dock space with resizable splits, tab tear-out,
    // floating in-window panels, live 5-way + outer drop-zone previews,
    // and optional multi-OS-window popout via UIViewportManager.
    class UIDockSpace : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIDockSpace)
        UIDockSpace();

        // Dock a panel relative to an existing panel title (or root if targetTitle is empty / not found).
        Ref<UIDockNode> AddPanel(
            const std::string& title,
            const Ref<UIElement>& content,
            UIDockDropZone zone = UIDockDropZone::Center,
            const std::string& targetTitle = {},
            float ratio = 0.5f,
            UIDockNodeFlags flags = UIDockNodeFlags::None
        );

        // Dock a panel into a specific node & zone.
        Ref<UIDockNode> DockPanel(
            const std::string& title,
            const Ref<UIElement>& content,
            UIDockDropZone zone,
            const Ref<UIDockNode>& targetNode,
            float ratio = 0.5f,
            size_t insertTabIndex = SIZE_MAX
        );

        // Detach/float a panel as an in-window UIWindow (optionally starting an immediate drag).
        Ref<UIWindow> FloatPanel(
            const std::string& title,
            const Ref<UIElement>& content,
            UIVec2 pos,
            UIVec2 size = { 440.0f, 320.0f },
            bool startDrag = false
        );

        void SetViewportManager(UIViewportManager* manager) { m_ViewportManager = manager; }
        // Asked when the user closes a panel's window (a floating window's X, a torn-off OS window's X): false keeps it open -- an
        // editor with unsaved changes asks first, then closes it itself (RemovePanel / UIViewportManager::ClosePanel).
        std::function<bool(const std::string& title)> CanClosePanel;
        UIViewportManager* GetViewportManager() const { return m_ViewportManager; }
        void SetContext(UIContext* context) { m_Context = context; }
        // The context set, else the one dispatching events now (UIContext::GetCurrent: a dock space inside a window that can be torn
        // off into its own OS window -- an asset window's -- leaves it unset, so its menus and drags use the window it is in).
        UIContext* GetContext() const;
        bool IsDragging() const { return m_DraggingSplitter != nullptr || m_ExternalDragActive; }

        // External drag integration (used by UIViewportManager when dragging a secondary OS window over the dockspace).
        void UpdateDockPreview(UIVec2 localPos);
        void ClearDockPreview();
        bool HasActiveDropZone() const { return m_HoverDropZone != UIDockDropZone::None; }
        bool CommitDockDrop(const std::string& title, const Ref<UIElement>& content);
        void PaintSplittersOverlay(UIDrawList& drawList, const UITheme& theme) const;
        void PaintOverlay(UIDrawList& drawList, const UITheme& theme) const;

        const Ref<UIDockNode>& GetRootNode() const { return m_RootNode; }
        Ref<UIDockNode> FindNodeByPanelTitle(const std::string& title) const;
        // The floating window showing `title` (null: none).
        Ref<UIWindow> FindFloatingWindow(const std::string& title) const;
        // `title` is open anywhere: docked, floating, or torn off into its own OS window.
        bool HasPanel(const std::string& title) const;
        bool SetPanelFlags(const std::string& title, UIDockNodeFlags flags);
        // A muted text after a docked panel's tab title (a count: "Scene Hierarchy 12"); kept by title, so it stays when the panel
        // is docked elsewhere. A floating window's title bar does not show it. Empty clears it.
        void SetPanelBadge(const std::string& title, const std::string& badge);
        bool RemovePanel(const std::string& title);

        // Panels the user closes and brings back (an asset window's own dock space, as Unreal's asset editors): each tab gets a
        // close mark (X; a middle click) and a right-click menu with Hide Tab, a floating panel's X closes it the same way, and
        // the dock space keeps a closed panel's content and where it was (beside which panels, which side, how big, or its
        // floating window's place) -- ReopenPanel puts it back there. SaveLayout / LoadLayout keep the closed ones too. Off (the
        // default, the editor's main dock space): tabs have no close mark and a closed floating panel is dropped.
        void SetTabsClosable(bool closable);
        bool GetTabsClosable() const { return m_TabsClosable; }
        // Closes `title` as the user's X does (CanClosePanel is asked first; false keeps it). False: not open or kept.
        bool ClosePanel(const std::string& title);
        // Puts a closed panel back where it was (false: not a closed panel).
        bool ReopenPanel(const std::string& title);
        bool IsPanelClosed(const std::string& title) const { return m_ClosedPanels.contains(title); }
        // After ClosePanel closed a panel (a Window menu's check mark).
        std::function<void(const std::string& title)> OnPanelClosed;
        bool BeginPanelDrag(const std::string& title, UIVec2 pointerPos);

        void ClearPanels();
        bool SaveLayout(const std::filesystem::path& path) const;
        bool LoadLayout(const std::filesystem::path& path);
        // Incremented on every user layout mutation (dock, float, close, split resize, tab switch) for auto-save.
        uint64_t GetLayoutVersion() const { return m_LayoutVersion; }
        void MarkLayoutDirty() { ++m_LayoutVersion; }

        UIElement* HitTest(const UIVec2& pos) override;
        UICursorShape GetCursorShape(const UIVec2& pos) const override;
        bool OnPointerLeave(const UIPointerEvent& e) override;
        bool OnPointerDown(const UIPointerEvent& e) override;
        bool OnPointerMove(const UIPointerEvent& e) override;
        bool OnPointerUp(const UIPointerEvent& e) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        // Where a closed panel was: a floating window's place, or the panels it was next to (Near: the panels of its tab group,
        // Zone Center and its tab index; or of the other side of its split, Zone that side and Ratio its share of the split).
        struct ClosedPanel
        {
            Ref<UIElement> Content;
            bool Floating = false;
            UIVec2 FloatPos{ 0.0f, 0.0f };
            UIVec2 FloatSize{ 440.0f, 320.0f };
            UIDockDropZone Zone = UIDockDropZone::Center;
            float Ratio = 0.5f;
            size_t TabIndex = SIZE_MAX;
            std::vector<std::string> Near;
        };
        ClosedPanel RestoreHint(const std::string& title) const;
        // The smallest node holding every open panel of `titles` (null: none open).
        Ref<UIDockNode> FindCommonNode(const std::vector<std::string>& titles) const;
        void ShowTabMenu(const std::string& title, const UIRect& tabRect);

        Ref<UITabPanel> CreateLeafTabPanel();
        void HookTabPanel(const Ref<UITabPanel>& tabPanel);
        void HookFloatingWindow(const Ref<UIWindow>& win);
        void CloseFloatingWindow(const Ref<UIWindow>& win);
        void CompactTree();
        bool CompactNode(Ref<UIDockNode>& node);

        void ArrangeNode(const Ref<UIDockNode>& node, const UIRect& rect);
        // The least width (horizontal) or height a node can take: a panel's is its content's min_width / min_height from the theme
        // (the widest of its tabs, at least kMinNodeExtent); a split's adds up along its axis and takes the larger across it.
        float NodeMinExtent(const UIDockNode* node, bool horizontal) const;
        // Where a split's divider goes: at its ratio, moved so both sides keep their least extent; when the room is too small for
        // both, shared in proportion to them. The ratio itself is kept, so the layout comes back when there is room again.
        float SplitFirstExtent(const UIDockNode* node, float avail, bool horizontal) const;
        UIDockNode* HitTestSplitter(UIDockNode* node, UIVec2 pos) const;
        Ref<UIDockNode> FindLeafAt(const Ref<UIDockNode>& node, UIVec2 pos) const;
        Ref<UIDockNode> FindNodeByTitleRecursive(const Ref<UIDockNode>& node, const std::string& title) const;
        Ref<UIDockNode> FindNodeByTabPanel(const Ref<UIDockNode>& node, const UITabPanel* panel) const;
        void PaintSplitters(UIDrawList& drawList, const UITheme& theme, const UIDockNode* node) const;
        void PaintDockOverlay(UIDrawList& drawList, const UITheme& theme) const;

        struct DropZoneHit
        {
            UIDockDropZone Zone = UIDockDropZone::None;
            Ref<UIDockNode> TargetNode;
            UIRect PreviewRect{};
            bool IsTabBarDrop = false;
            size_t InsertTabIndex = SIZE_MAX;
            float TabInsertX = 0.0f;
        };
        DropZoneHit ComputeDropZone(UIVec2 localPos) const;
        float ComputeDropRatio(UIDockDropZone zone, const UIDockNode* target, const std::string& title, UIElement* content = nullptr) const;
        void BringFloatingWindowToFront(UIWindow* win);

        // The room between two docked panels: the theme's DockSpace gap (a page-coloured gap between lifted panels), at least 1.
        float SplitterThickness() const { const float gap = GetResolvedStyle().Gap; return gap >= 1.0f ? gap : 1.0f; }
        static constexpr float kSplitterHitHalfExtent = 4.0f;
        static constexpr float kMinNodeExtent = 34.0f;

        Ref<UIDockNode> m_RootNode;
        Ref<UIElement> m_DockHost;     // Hosts all leaf UITabPanels
        Ref<UIElement> m_SplitterHost; // Paints splitters above docked panels, below floating windows
        Ref<UIAnchorBox> m_FloatHost;  // Hosts floating UIWindows above docked panels & splitters
        Ref<UIElement> m_OverlayHost;  // Paints dock drop-zone previews on top
        std::vector<Ref<UIWindow>> m_FloatingWindows;
        std::unordered_map<std::string, UIDockNodeFlags> m_PanelFlags;
        std::unordered_map<std::string, std::string> m_PanelBadges;
        std::unordered_map<std::string, UIVec2> m_PreferredPanelSizes;
        std::map<std::string, ClosedPanel> m_ClosedPanels;
        bool m_TabsClosable = false;
        std::string m_ActiveDragTitle;
        UIVec2 m_ActiveDragDesiredSize{ 0.0f, 0.0f };

        UIDockNode* m_DraggingSplitter = nullptr;
        UIDockNode* m_HoveredSplitter = nullptr;
        uint64_t m_LayoutVersion = 0;
        bool m_ExternalDragActive = false;
        UIDockDropZone m_HoverDropZone = UIDockDropZone::None;
        Ref<UIDockNode> m_HoverTargetNode;
        UIRect m_HoverPreviewRect{};
        bool m_HoverIsTabBarDrop = false;
        size_t m_HoverInsertTabIndex = SIZE_MAX;
        float m_HoverTabInsertX = 0.0f;

        UIContext* m_Context = nullptr;
        UIViewportManager* m_ViewportManager = nullptr;
    };
}

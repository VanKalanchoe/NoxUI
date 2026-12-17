#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Widgets/UIScrollBar.h"

namespace NoxUI
{
    class UITextInput;

    struct UITreeNode
    {
        uint64_t Id = 0;
        std::string Label;
        bool Expanded = true;
        UIColor TagColor{ 0.24f, 0.56f, 0.96f, 1.0f };
        std::vector<UITreeNode> Children;

        std::string Badge;
        bool IsFolder = false;
        bool HasVisibilityToggle = false;
        bool IsVisible = true;
        bool IsVisibleInHierarchy = true;
        bool IsDimmed = false;
        bool Draggable = true;
        UIColor LabelColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // alpha > 0 overrides theme text color
        // Optional custom icon painter (replaces folder/tag dot when set).
        std::function<void(UIDrawList&, UIVec2 center, float size, UIColor color)> OnPaintIcon;
    };

    // Virtualized tree view: only paints & hit-tests rows inside the visible scroll window.
    class UITreeView : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UITreeView)
        UITreeView();

        void SetNodes(std::vector<UITreeNode> nodes);
        std::vector<UITreeNode>& GetNodes() { return m_Nodes; }

        void SetSelectedId(uint64_t id);
        uint64_t GetSelectedId() const { return m_PrimarySelectedId; }

        void SetSelectedIds(std::unordered_set<uint64_t> ids, uint64_t primaryId = 0);
        const std::unordered_set<uint64_t>& GetSelectedIds() const { return m_SelectedIds; }

        std::vector<uint64_t> GetVisibleIdsInOrder() const;
        void BeginRename(uint64_t id, const std::string& initialText = {});
        void CancelRename();
        bool IsRenaming() const { return m_RenameId != 0; }
        void EnsureVisible(uint64_t id);

        float RowHeight = 24.0f;
        float IndentWidth = 16.0f;
        // A 1 px line under each open folder's chevron down the rows inside it (the theme's "TreeGuide", else "Border").
        bool IndentGuides = true;
        float TopPadding = 6.0f;
        float ScrollSpeed = 48.0f;
        bool ShowTagDots = true;
        std::string EmptyText = "No items";
        // The eye at a row's right end (nodes with HasVisibilityToggle): its tooltip while the row is shown / hidden; with
        // EyeOnHover the eye of a shown row is drawn only under the pointer (a hidden row's always: Unity's hierarchy).
        std::string EyeTooltipShown = "Visible. Click to hide.";
        std::string EyeTooltipHidden = "Hidden. Click to show.";
        bool EyeOnHover = false;

        std::function<void(uint64_t)> OnSelect;
        std::function<void(uint64_t id, bool ctrl, bool shift)> OnRowClick;
        std::function<void()> OnClearSelection;
        std::function<void(uint64_t)> OnDoubleClick;
        std::function<void(uint64_t id, bool expanded)> OnToggleExpand;
        std::function<void(uint64_t id, bool visible)> OnToggleVisibility;
        std::function<void(uint64_t id, const UIVec2& screenPos)> OnContextMenu;
        std::function<void(uint64_t id, const std::string& newName)> OnRename;
        std::function<void(uint64_t draggedId, uint64_t targetId)> OnDropNode;
        std::function<void()> OnDeleteRequested;
        std::function<void()> OnFocusRequested;
        std::function<std::optional<UIDragPayload>(uint64_t draggedId)> OnBuildDragPayload;

        bool OnPointerMove(const UIPointerEvent& e) override;
        bool OnPointerLeave(const UIPointerEvent& e) override;
        bool OnPointerDown(const UIPointerEvent& e) override;
        bool OnPointerUp(const UIPointerEvent& e) override;
        bool OnMouseWheel(const UIPointerEvent& e) override;
        bool OnKeyDown(const UIKeyEvent& e) override;

    protected:
        void OnUpdate(float dt) override;
        UIVec2 ComputeDesiredSize() override;
        void ArrangeChildren(const UIRect& contentRect) override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        struct FlatRow
        {
            UITreeNode* Node = nullptr;
            uint32_t Depth = 0;
        };

        void RebuildFlatRows();
        void AppendFlatRows(UITreeNode& node, uint32_t depth);
        int RowIndexAt(float y) const;
        int FindFlatIndex(uint64_t id) const;
        float TotalContentHeight() const;
        void CommitRename();
        bool HitTestEyeButton(const FlatRow& row, const UIVec2& pos) const;

        std::vector<UITreeNode> m_Nodes;
        std::vector<FlatRow> m_FlatRows;
        std::unordered_set<uint64_t> m_SelectedIds;
        uint64_t m_PrimarySelectedId = 0;

        int m_HoveredRow = -1;
        int m_HoveredEyeRow = -1;
        float m_ScrollY = 0.0f;
        UIScrollBar m_ScrollBar;

        uint64_t m_PendingSingleSelectId = 0;
        uint64_t m_LastClickId = 0;
        uint64_t m_LastClickMs = 0; // (GetTimeMs of the last click: double clicks)

        uint64_t m_RenameId = 0;
        Ref<UITextInput> m_RenameInput;
    };
}

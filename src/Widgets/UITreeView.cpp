#include "NoxUI/Widgets/UITreeView.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIIcons.h"
#include "NoxUI/Widgets/UILabel.h"
#include "NoxUI/Widgets/UITextInput.h"

namespace NoxUI
{
    namespace
    {
        constexpr float kEyeHitW = 24.0f;

        void AddQuadBezier(UIDrawList& drawList, const glm::vec2& p0, const glm::vec2& q, const glm::vec2& p2,
                           float thickness, const glm::vec4& color)
        {
            const glm::vec2 c1 = p0 + (2.0f / 3.0f) * (q - p0);
            const glm::vec2 c2 = p2 + (2.0f / 3.0f) * (q - p2);
            drawList.AddBezier(p0, c1, c2, p2, thickness, color);
        }

        void AddLineSegment(UIDrawList& drawList, const glm::vec2& a, const glm::vec2& b,
                            float thickness, const glm::vec4& color)
        {
            drawList.AddBezier(a, glm::mix(a, b, 1.0f / 3.0f), glm::mix(a, b, 2.0f / 3.0f), b, thickness, color);
        }

        // Godot's / Unreal's eye matching the ImGui implementation (SceneHierarchyPanel.cpp:382-404).
        void DrawEyeIcon(UIDrawList& drawList, const glm::vec2& centre, float size, bool open, const glm::vec4& color)
        {
            const float r = size * 0.42f;
            const glm::vec2 left(centre.x - r, centre.y);
            const glm::vec2 right(centre.x + r, centre.y);
            if (open)
            {
                AddQuadBezier(drawList, left, { centre.x, centre.y - r * 1.25f }, right, 1.5f, color);
                AddQuadBezier(drawList, left, { centre.x, centre.y + r * 1.25f }, right, 1.5f, color);
                const float pupilR = r * 0.38f;
                drawList.AddRoundedRect(
                    { centre.x - pupilR, centre.y - pupilR },
                    { centre.x + pupilR, centre.y + pupilR },
                    color,
                    glm::vec4(pupilR)
                );
            }
            else
            {
                // A closed lid with three lashes.
                AddQuadBezier(drawList, left, { centre.x, centre.y + r * 1.1f }, right, 1.5f, color);
                for (float t : { -0.55f, 0.0f, 0.55f })
                {
                    const glm::vec2 base(centre.x + t * r, centre.y + r * 0.55f * (1.0f - t * t * 0.6f));
                    AddLineSegment(drawList, base, { base.x + t * r * 0.35f, base.y + r * 0.45f }, 1.2f, color);
                }
            }
        }
    }

    UITreeView::UITreeView()
    {
        StyleClass = "TreeView";
        DrawBackground = true;
        ClipChildren = true;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;

        m_RenameInput = Ref<UITextInput>(new UITextInput("", ""));
        m_RenameInput->Visible = false;
        m_RenameInput->OnSubmit = [this](const std::string&) { CommitRename(); };
        AddChild(m_RenameInput);

        OnDragStart = [this]() -> std::optional<UIDragPayload>
        {
            const UIContext* ctx = UIContext::GetCurrent();
            const UIVec2 pos = ctx ? ctx->GetLastMousePos() : UIVec2{ 0.0f, 0.0f };
            const int idx = RowIndexAt(pos.y);
            if (idx < 0)
                return std::nullopt;
            const FlatRow& row = m_FlatRows[idx];
            if (!row.Node || !row.Node->Draggable)
                return std::nullopt;
            if (OnBuildDragPayload)
                return OnBuildDragPayload(row.Node->Id);
            return UIDragPayload{ "TREE_NODE", row.Node->Label, row.Node->Id };
        };

        OnDrop = [this](const UIDragPayload& payload) -> bool
        {
            if (payload.Type != "SCENE_HIERARCHY_ENTITY" && payload.Type != "SCENE_HIERARCHY_FOLDER" && payload.Type != "TREE_NODE")
                return false;
            const UIContext* ctx = UIContext::GetCurrent();
            const UIVec2 pos = ctx ? ctx->GetLastMousePos() : UIVec2{ 0.0f, 0.0f };
            const int idx = RowIndexAt(pos.y);
            const uint64_t targetId = (idx >= 0 && m_FlatRows[idx].Node) ? m_FlatRows[idx].Node->Id : 0;
            if (OnDropNode)
                OnDropNode(payload.UserId, targetId);
            return true;
        };
    }

    void UITreeView::SetNodes(std::vector<UITreeNode> nodes)
    {
        m_Nodes = std::move(nodes);
        RebuildFlatRows();
    }

    void UITreeView::SetSelectedId(uint64_t id)
    {
        m_SelectedIds.clear();
        if (id != 0)
            m_SelectedIds.insert(id);
        m_PrimarySelectedId = id;
    }

    void UITreeView::SetSelectedIds(std::unordered_set<uint64_t> ids, uint64_t primaryId)
    {
        m_SelectedIds = std::move(ids);
        if (primaryId != 0 && m_SelectedIds.contains(primaryId))
            m_PrimarySelectedId = primaryId;
        else if (!m_SelectedIds.empty())
            m_PrimarySelectedId = *m_SelectedIds.begin();
        else
            m_PrimarySelectedId = 0;
    }

    std::vector<uint64_t> UITreeView::GetVisibleIdsInOrder() const
    {
        std::vector<uint64_t> ids;
        ids.reserve(m_FlatRows.size());
        for (const FlatRow& row : m_FlatRows)
        {
            if (row.Node)
                ids.push_back(row.Node->Id);
        }
        return ids;
    }

    int UITreeView::FindFlatIndex(uint64_t id) const
    {
        for (int i = 0; i < static_cast<int>(m_FlatRows.size()); ++i)
        {
            if (m_FlatRows[i].Node && m_FlatRows[i].Node->Id == id)
                return i;
        }
        return -1;
    }

    float UITreeView::TotalContentHeight() const
    {
        return TopPadding * 2.0f + static_cast<float>(m_FlatRows.size()) * RowHeight;
    }

    void UITreeView::EnsureVisible(uint64_t id)
    {
        const int idx = FindFlatIndex(id);
        if (idx < 0)
            return;
        const float viewH = GetBounds().Height();
        if (viewH <= 1.0f)
            return;
        const float rowTop = TopPadding + static_cast<float>(idx) * RowHeight;
        const float rowBottom = rowTop + RowHeight;
        if (rowTop < m_ScrollY + TopPadding)
            m_ScrollY = std::max(0.0f, rowTop - TopPadding);
        else if (rowBottom > m_ScrollY + viewH - TopPadding)
            m_ScrollY = std::max(0.0f, rowBottom + TopPadding - viewH);
    }

    void UITreeView::BeginRename(uint64_t id, const std::string& initialText)
    {
        const int idx = FindFlatIndex(id);
        if (idx < 0 || !m_FlatRows[idx].Node)
            return;
        EnsureVisible(id);
        m_RenameId = id;
        m_RenameInput->Text = initialText.empty() ? m_FlatRows[idx].Node->Label : initialText;
        m_RenameInput->Visible = true;
        if (UIContext* ctx = UIContext::GetCurrent())
            ctx->SetFocus(m_RenameInput.get());
    }

    void UITreeView::CancelRename()
    {
        if (m_RenameId == 0)
            return;
        m_RenameId = 0;
        m_RenameInput->Visible = false;
        if (UIContext* ctx = UIContext::GetCurrent())
            ctx->SetFocus(this);
    }

    void UITreeView::CommitRename()
    {
        if (m_RenameId == 0)
            return;
        const uint64_t id = m_RenameId;
        const std::string newName = m_RenameInput->Text;
        CancelRename();
        if (OnRename && !newName.empty())
            OnRename(id, newName);
    }

    void UITreeView::RebuildFlatRows()
    {
        m_FlatRows.clear();
        for (auto& node : m_Nodes)
            AppendFlatRows(node, 0);

        const float contentH = TotalContentHeight();
        const float maxScroll = std::max(0.0f, contentH - GetBounds().Height());
        m_ScrollY = std::clamp(m_ScrollY, 0.0f, maxScroll);
    }

    void UITreeView::AppendFlatRows(UITreeNode& node, uint32_t depth)
    {
        m_FlatRows.push_back({ &node, depth });
        if (node.Expanded)
        {
            for (auto& child : node.Children)
                AppendFlatRows(child, depth + 1);
        }
    }

    int UITreeView::RowIndexAt(float y) const
    {
        const UIRect& b = GetBounds();
        if (y < b.Min.y || y > b.Max.y)
            return -1;
        const float relY = y - b.Min.y - TopPadding + m_ScrollY;
        const int idx = static_cast<int>(std::floor(relY / RowHeight));
        if (idx < 0 || idx >= static_cast<int>(m_FlatRows.size()))
            return -1;
        return idx;
    }

    bool UITreeView::HitTestEyeButton(const FlatRow& row, const UIVec2& pos) const
    {
        if (!row.Node || !row.Node->HasVisibilityToggle)
            return false;
        const UIRect& b = GetBounds();
        const float rightEdge = b.Max.x - UIScrollBar::kLaneWidth;
        return pos.x >= rightEdge - kEyeHitW && pos.x <= rightEdge;
    }

    void UITreeView::OnUpdate(float dt)
    {
        m_ScrollBar.SetGeometry(GetBounds(), TotalContentHeight(), GetBounds().Height());
        bool hovered = false;
        if (const UIContext* ctx = UIContext::GetCurrent())
            hovered = ctx->GetHovered() == this && m_ScrollBar.Contains(ctx->GetLastMousePos());
        m_ScrollBar.Update(dt, hovered);
    }

    bool UITreeView::OnPointerMove(const UIPointerEvent& e)
    {
        if (m_ScrollBar.OnPointerMove(e.Position, m_ScrollY))
            return true;
        // Over the scroll bar's lane no row is under the pointer.
        m_HoveredRow = m_ScrollBar.Contains(e.Position) ? -1 : RowIndexAt(e.Position.y);
        m_HoveredEyeRow = (m_HoveredRow >= 0 && HitTestEyeButton(m_FlatRows[m_HoveredRow], e.Position)) ? m_HoveredRow : -1;
        if (m_HoveredEyeRow >= 0 && m_FlatRows[m_HoveredEyeRow].Node)
        {
            Tooltip = m_FlatRows[m_HoveredEyeRow].Node->IsVisible ? EyeTooltipShown : EyeTooltipHidden;
        }
        else
        {
            Tooltip.clear();
        }
        return true;
    }

    bool UITreeView::OnPointerLeave(const UIPointerEvent&)
    {
        m_HoveredRow = -1;
        m_HoveredEyeRow = -1;
        Tooltip.clear();
        return false;
    }

    bool UITreeView::OnPointerDown(const UIPointerEvent& e)
    {
        if (!IsEnabled())
            return UIElement::OnPointerDown(e);

        if (m_RenameId != 0 && !m_RenameInput->GetBounds().Contains(e.Position))
            CommitRename();

        if (e.Button == 1)
        {
            m_ScrollBar.SetGeometry(GetBounds(), TotalContentHeight(), GetBounds().Height());
            if (m_ScrollBar.OnPointerDown(e.Position, m_ScrollY))
            {
                // The bar's drag, not a drag of the row under it.
                if (UIContext* ctx = UIContext::GetCurrent())
                    ctx->CancelPendingDrag();
                return true;
            }
        }

        const int idx = RowIndexAt(e.Position.y);
        if (idx < 0)
        {
            if (e.Button == 1)
            {
                m_SelectedIds.clear();
                m_PrimarySelectedId = 0;
                if (OnClearSelection)
                    OnClearSelection();
                return true;
            }
            if (e.Button == 3 && OnContextMenu)
            {
                OnContextMenu(0, e.Position);
                return true;
            }
            return false;
        }

        FlatRow& row = m_FlatRows[idx];
        const uint64_t nodeId = row.Node->Id;

        if (e.Button == 1)
        {
            if (HitTestEyeButton(row, e.Position))
            {
                if (OnToggleVisibility)
                    OnToggleVisibility(nodeId, !row.Node->IsVisible);
                return true;
            }

            const float indentX = GetBounds().Min.x + 8.0f + static_cast<float>(row.Depth) * IndentWidth;
            if (!row.Node->Children.empty() && e.Position.x >= indentX - 4.0f && e.Position.x <= indentX + 16.0f)
            {
                row.Node->Expanded = !row.Node->Expanded;
                const bool expanded = row.Node->Expanded;
                RebuildFlatRows();
                if (OnToggleExpand)
                    OnToggleExpand(nodeId, expanded);
                return true;
            }

            const uint64_t now = GetTimeMs(); // (the UI's clock: SetTimeSource)
            const bool isDoubleClick = (nodeId == m_LastClickId) && (now - m_LastClickMs) < 350;
            m_LastClickId = nodeId;
            m_LastClickMs = now;

            if (isDoubleClick && OnDoubleClick)
                OnDoubleClick(nodeId);

            const bool ctrl = (e.Modifiers & UIMod::Ctrl) != 0;
            const bool shift = (e.Modifiers & UIMod::Shift) != 0;

            if (!ctrl && !shift && m_SelectedIds.contains(nodeId) && m_SelectedIds.size() > 1)
            {
                // Preserve multi-selection on press so dragging a multi-selection works; narrow on clean click release.
                m_PendingSingleSelectId = nodeId;
            }
            else if (OnRowClick)
            {
                OnRowClick(nodeId, ctrl, shift);
            }
            else
            {
                SetSelectedId(nodeId);
                if (OnSelect)
                    OnSelect(nodeId);
            }
            return true;
        }

        if (e.Button == 3)
        {
            if (OnContextMenu)
                OnContextMenu(nodeId, e.Position);
            return true;
        }

        return false;
    }

    bool UITreeView::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == 1 && m_ScrollBar.OnPointerUp())
            return true;
        if (e.Button == 1 && m_PendingSingleSelectId != 0)
        {
            const uint64_t pending = m_PendingSingleSelectId;
            m_PendingSingleSelectId = 0;
            const int idx = RowIndexAt(e.Position.y);
            if (idx >= 0 && m_FlatRows[idx].Node && m_FlatRows[idx].Node->Id == pending)
            {
                if (OnRowClick)
                    OnRowClick(pending, false, false);
                else
                {
                    SetSelectedId(pending);
                    if (OnSelect)
                        OnSelect(pending);
                }
            }
            return true;
        }
        return UIElement::OnPointerUp(e);
    }

    bool UITreeView::OnMouseWheel(const UIPointerEvent& e)
    {
        const float contentH = TotalContentHeight();
        const float maxScroll = std::max(0.0f, contentH - GetBounds().Height());
        if (maxScroll <= 0.0f)
            return false;

        m_ScrollY = std::clamp(m_ScrollY - e.ScrollDelta.y * ScrollSpeed, 0.0f, maxScroll);
        m_ScrollBar.NotifyScrolled();
        return true;
    }

    bool UITreeView::OnKeyDown(const UIKeyEvent& e)
    {
        const UIKey key = static_cast<UIKey>(e.KeyCode);
        if (m_RenameId != 0)
        {
            if (key == UIKey::Escape)
            {
                CancelRename();
                return true;
            }
            return false;
        }

        if (m_FlatRows.empty())
            return false;

        if (key == UIKey::Up || key == UIKey::Down)
        {
            int cur = FindFlatIndex(m_PrimarySelectedId);
            if (cur < 0)
                cur = 0;
            else
                cur = std::clamp(cur + (key == UIKey::Up ? -1 : 1), 0, static_cast<int>(m_FlatRows.size()) - 1);
            const uint64_t nextId = m_FlatRows[cur].Node->Id;
            const bool shift = (e.Modifiers & UIMod::Shift) != 0;
            if (OnRowClick)
                OnRowClick(nextId, false, shift);
            else
            {
                SetSelectedId(nextId);
                if (OnSelect)
                    OnSelect(nextId);
            }
            EnsureVisible(nextId);
            return true;
        }

        if (key == UIKey::Right || key == UIKey::Left)
        {
            const int cur = FindFlatIndex(m_PrimarySelectedId);
            if (cur < 0 || !m_FlatRows[cur].Node)
                return false;
            UITreeNode* node = m_FlatRows[cur].Node;
            const bool wantExpand = (key == UIKey::Right);
            if (!node->Children.empty() && node->Expanded != wantExpand)
            {
                node->Expanded = wantExpand;
                const uint64_t id = node->Id;
                RebuildFlatRows();
                if (OnToggleExpand)
                    OnToggleExpand(id, wantExpand);
                return true;
            }
            return false;
        }

        if (key == UIKey::F2 && !e.Repeat && m_PrimarySelectedId != 0)
        {
            BeginRename(m_PrimarySelectedId);
            return true;
        }

        if (key == UIKey::Delete && !e.Repeat && OnDeleteRequested)
        {
            OnDeleteRequested();
            return true;
        }

        if (key == UIKey::F && !e.Repeat && OnFocusRequested)
        {
            OnFocusRequested();
            return true;
        }

        return false;
    }

    UIVec2 UITreeView::ComputeDesiredSize()
    {
        return { std::max(MinSize.x, 180.0f), std::max(MinSize.y, RowHeight * 4.0f) };
    }

    void UITreeView::ArrangeChildren(const UIRect& contentRect)
    {
        if (m_RenameId == 0 || !m_RenameInput->Visible)
            return;

        const int idx = FindFlatIndex(m_RenameId);
        if (idx < 0)
        {
            CancelRename();
            return;
        }

        const float y0 = contentRect.Min.y + TopPadding + static_cast<float>(idx) * RowHeight - m_ScrollY;
        const float iconPad = (m_FlatRows[idx].Node->IsFolder || m_FlatRows[idx].Node->OnPaintIcon) ? 33.0f : (ShowTagDots ? 28.0f : 16.0f);
        const float x0 = contentRect.Min.x + 8.0f + static_cast<float>(m_FlatRows[idx].Depth) * IndentWidth + iconPad;
        const float x1 = std::max(x0 + 40.0f, contentRect.Max.x - 36.0f);
        m_RenameInput->Measure();
        m_RenameInput->Arrange({ { x0, y0 + 1.0f }, { x1, y0 + RowHeight - 1.0f } });
    }

    void UITreeView::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);

        const UIRect& b = GetBounds();
        const UIStyleBox& style = GetResolvedStyle();
        if (b.Height() <= 1.0f)
            return;

        drawList.PushClipRect(b.Min, b.Max, ChildClipRadii()); // (square unless the tree draws its background)

        const UIColor accent = theme.GetToken("Accent", { 0.24f, 0.56f, 0.96f, 1.0f });
        const UIColor textMuted = theme.GetToken("TextMuted", { 0.62f, 0.67f, 0.76f, 1.0f });

        if (m_FlatRows.empty())
        {
            if (!EmptyText.empty())
            {
                const UIVec2 msgSize = UILabel::MeasureText(EmptyText, nullptr, style.FontSize);
                drawList.AddText(
                    EmptyText,
                    nullptr,
                    { b.Min.x + (b.Width() - msgSize.x) * 0.5f, b.Min.y + std::min(40.0f, b.Height() * 0.25f) },
                    style.FontSize,
                    textMuted
                );
            }
            drawList.PopClipRect();
            return;
        }

        const UIContext* ctx = UIContext::GetCurrent();
        int dragTargetRow = -1;
        if (ctx && ctx->IsDragging() && b.Contains(ctx->GetLastMousePos()))
        {
            const std::string& type = ctx->GetDragPayload().Type;
            if (type == "SCENE_HIERARCHY_ENTITY" || type == "SCENE_HIERARCHY_FOLDER" || type == "TREE_NODE")
                dragTargetRow = RowIndexAt(ctx->GetLastMousePos().y);
        }

        const int firstRow = std::max(0, static_cast<int>(std::floor((m_ScrollY - TopPadding) / RowHeight)));
        const int lastRow = std::min(static_cast<int>(m_FlatRows.size()),
                                     static_cast<int>(std::ceil((m_ScrollY - TopPadding + b.Height()) / RowHeight)) + 1);

        const float rightContentEnd = b.Max.x - UIScrollBar::kLaneWidth;
        const UIColor guide = theme.GetToken("TreeGuide", theme.GetToken("Border", { 1.0f, 1.0f, 1.0f, 0.08f }));

        for (int i = firstRow; i < lastRow; ++i)
        {
            const FlatRow& row = m_FlatRows[i];
            if (!row.Node)
                continue;
            const float y0 = b.Min.y + TopPadding + static_cast<float>(i) * RowHeight - m_ScrollY;
            const float y1 = y0 + RowHeight;

            const bool selected = m_SelectedIds.contains(row.Node->Id);
            if (i == dragTargetRow)
            {
                drawList.AddRoundedRect(
                    { b.Min.x + 3.0f, y0 + 1.0f },
                    { rightContentEnd, y1 - 1.0f },
                    { accent.r, accent.g, accent.b, 0.22f },
                    glm::vec4(4.0f),
                    1.5f,
                    accent
                );
            }
            else if (selected)
            {
                // "RowSelected" (fill) and "RowSelectedEdge" (an edge, none when its alpha is 0); a theme without them gets a
                // see-through accent with an accent edge.
                const UIColor selFill = theme.GetToken("RowSelected", { accent.r, accent.g, accent.b, 0.28f });
                const UIColor selEdge = theme.GetToken("RowSelectedEdge", { accent.r, accent.g, accent.b, 0.70f });
                drawList.AddRoundedRect(
                    { b.Min.x + 3.0f, y0 + 1.0f },
                    { rightContentEnd, y1 - 1.0f },
                    selFill,
                    glm::vec4(6.0f),
                    selEdge.a > 0.0f ? 1.0f : 0.0f,
                    selEdge
                );
            }
            else if (i == m_HoveredRow)
            {
                // "RowHover" (a solid colour); a theme without it gets a see-through white.
                drawList.AddRoundedRect(
                    { b.Min.x + 3.0f, y0 + 1.0f },
                    { rightContentEnd, y1 - 1.0f },
                    theme.GetToken("RowHover", { 1.0f, 1.0f, 1.0f, 0.06f }),
                    glm::vec4(4.0f)
                );
            }

            const float alphaMult = row.Node->IsDimmed ? 0.5f : 1.0f;
            const float xBase = b.Min.x + 8.0f + static_cast<float>(row.Depth) * IndentWidth;
            const float cy = (y0 + y1) * 0.5f;

            // Indent guides: a 1 px line under each open folder's chevron, down the rows inside it ("TreeGuide", else "Border").
            if (IndentGuides && row.Depth > 0 && guide.a > 0.0f)
            {
                for (uint32_t level = 0; level < row.Depth; ++level)
                {
                    const float gx = std::round(b.Min.x + 8.0f + static_cast<float>(level) * IndentWidth + 5.0f);
                    drawList.AddRoundedRect({ gx, y0 }, { gx + 1.0f, y1 }, guide, glm::vec4(0.0f));
                }
            }

            if (!row.Node->Children.empty())
            {
                Icons::DrawChevron(drawList, { xBase + 5.0f, cy }, 7.5f, row.Node->Expanded, textMuted, 1.5f);
            }

            if (row.Node->OnPaintIcon)
            {
                UIColor icCol = row.Node->TagColor.a > 0.0f ? row.Node->TagColor : textMuted;
                icCol.a *= alphaMult;
                row.Node->OnPaintIcon(drawList, { xBase + 22.0f, cy }, 16.5f, icCol);
            }
            else if (row.Node->IsFolder)
            {
                // Folder icon (clean tabbed folder shape)
                drawList.AddRoundedRect(
                    { xBase + 15.0f, cy - 5.5f },
                    { xBase + 22.0f, cy - 3.0f },
                    { row.Node->TagColor.r, row.Node->TagColor.g, row.Node->TagColor.b, 0.9f * alphaMult },
                    glm::vec4(1.5f)
                );
                drawList.AddRoundedRect(
                    { xBase + 15.0f, cy - 3.5f },
                    { xBase + 27.0f, cy + 5.0f },
                    { row.Node->TagColor.r, row.Node->TagColor.g, row.Node->TagColor.b, alphaMult },
                    glm::vec4(2.0f)
                );
            }
            else if (ShowTagDots)
            {
                drawList.AddRoundedRect(
                    { xBase + 16.0f, cy - 3.5f },
                    { xBase + 23.0f, cy + 3.5f },
                    { row.Node->TagColor.r, row.Node->TagColor.g, row.Node->TagColor.b, row.Node->TagColor.a * alphaMult },
                    glm::vec4(3.5f)
                );
            }

            // Reserve space on the right for eye button and optional badge
            float labelRightLimit = rightContentEnd - 6.0f;
            if (row.Node->HasVisibilityToggle)
            {
                const float eyeCx = rightContentEnd - kEyeHitW * 0.5f;
                const bool eyeHover = (i == m_HoveredEyeRow);
                const bool faint = row.Node->IsVisible && !row.Node->IsVisibleInHierarchy;
                UIColor eyeColor = eyeHover ? style.TextColor : textMuted;
                if (faint)
                    eyeColor.a *= 0.5f;
                const float iconSize = std::max(14.0f, RowHeight * 0.68f);
                // (EyeOnHover: a shown row's eye only while the pointer is on the row; a hidden or half-hidden row's always)
                if (!EyeOnHover || !row.Node->IsVisible || faint || i == m_HoveredRow)
                    DrawEyeIcon(drawList, { eyeCx, cy }, iconSize, row.Node->IsVisible, eyeColor);
                labelRightLimit -= kEyeHitW;
            }

            if (!row.Node->Badge.empty())
            {
                const float badgeFontSize = std::max(11.0f, style.FontSize * 0.80f);
                const UIVec2 bSize = UILabel::MeasureText(row.Node->Badge, nullptr, badgeFontSize);
                const float bx0 = labelRightLimit - bSize.x - 10.0f;
                if (bx0 > xBase + 60.0f)
                {
                    drawList.AddRoundedRect(
                        { bx0, cy - bSize.y * 0.5f - 1.0f },
                        { labelRightLimit - 2.0f, cy + bSize.y * 0.5f + 1.0f },
                        { 1.0f, 1.0f, 1.0f, 0.07f },
                        glm::vec4(3.0f)
                    );
                    drawList.AddText(
                        row.Node->Badge,
                        nullptr,
                        { bx0 + 4.0f, cy - bSize.y * 0.5f },
                        badgeFontSize,
                        { textMuted.r, textMuted.g, textMuted.b, 0.9f * alphaMult }
                    );
                    labelRightLimit = bx0 - 6.0f;
                }
            }

            if (row.Node->Id != m_RenameId)
            {
                const float textStartX = xBase + ((row.Node->OnPaintIcon || row.Node->IsFolder) ? 35.0f : (ShowTagDots ? 30.0f : 16.0f));
                if (labelRightLimit > textStartX + 4.0f)
                {
                    drawList.PushClipRect({ textStartX, y0 }, { labelRightLimit, y1 });
                    UIColor textColor = row.Node->LabelColor.a > 0.0f ? row.Node->LabelColor : style.TextColor;
                    textColor.a *= alphaMult;
                    // A label longer than its room ends in "..." (never cut mid-letter at the edge).
                    const std::string label = UILabel::ElideText(row.Node->Label, nullptr, style.FontSize, labelRightLimit - textStartX);
                    const UIVec2 tSize = UILabel::MeasureText(label, nullptr, style.FontSize);
                    drawList.AddText(
                        label,
                        nullptr,
                        { textStartX, cy - tSize.y * 0.5f },
                        style.FontSize,
                        textColor
                    );
                    drawList.PopClipRect();
                }
            }
        }

        m_ScrollBar.SetGeometry(b, TotalContentHeight(), b.Height());
        m_ScrollBar.Paint(drawList, theme, m_ScrollY);

        drawList.PopClipRect();
    }

    void UITreeView::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(RowHeight, IndentWidth, IndentGuides, TopPadding, ScrollSpeed, ShowTagDots, EmptyText, EyeOnHover, m_PrimarySelectedId, m_HoveredRow, m_HoveredEyeRow, m_ScrollY,
          m_PendingSingleSelectId, m_LastClickId, m_LastClickMs, m_RenameId, m_RenameInput);
        uint64_t selected = 0; // (order-independent: the set's iteration order is not its content)
        for (const uint64_t id : m_SelectedIds)
            selected += id * 0x9E3779B97F4A7C15ull + (id >> 7);
        h(m_SelectedIds.size(), selected);
        m_ScrollBar.Hash(h);
        // The rows paint reads, live through their node pointers (GetNodes hands the nodes out to change): the row count and the rows in
        // view, by the same range as OnPaint.
        h.Add(m_FlatRows.size());
        const float viewHeight = GetBounds().Height();
        const int firstRow = std::max(0, static_cast<int>(std::floor((m_ScrollY - TopPadding) / RowHeight)));
        const int lastRow = std::min(static_cast<int>(m_FlatRows.size()), static_cast<int>(std::ceil((m_ScrollY - TopPadding + viewHeight) / RowHeight)) + 1);
        for (int i = firstRow; i < lastRow; ++i)
        {
            const FlatRow& row = m_FlatRows[static_cast<size_t>(i)];
            h(static_cast<const void*>(row.Node), row.Depth);
            if (const UITreeNode* node = row.Node)
                h(node->Id, node->Label, node->Expanded, node->TagColor, node->Children.size(), node->Badge, node->IsFolder, node->HasVisibilityToggle,
                  node->IsVisible, node->IsVisibleInHierarchy, node->IsDimmed, node->Draggable, node->LabelColor);
        }
    }
}

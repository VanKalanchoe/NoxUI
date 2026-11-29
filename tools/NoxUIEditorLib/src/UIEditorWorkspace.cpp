#include "NoxUIEditor/UIEditorWorkspace.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace NoxUI::Editor
{
    namespace
    {
        bool IsContainerTag(std::string_view tag)
        {
            return tag == "Element" || tag == "VStack" || tag == "HStack" || tag == "Grid" ||
                   tag == "DockPanel" || tag == "Canvas" || tag == "Overlay" ||
                   tag == "WrapBox" || tag == "ScrollView";
        }

        // Subtle Figma/Noesis dot-grid studio stage backdrop.
        class StageDotGridBackdrop : public UIElement
        {
        public:
            NOXUI_STATE_HASH(StageDotGridBackdrop)
            StageDotGridBackdrop()
            {
                HitTestMode = UIHitTestMode::None;
                DrawBackground = false;
                WidthMode = UISizeMode::Fill;
                HeightMode = UISizeMode::Fill;
            }

        protected:
            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                const UIColor bg = theme.GetToken("Background", { 0.047f, 0.055f, 0.075f, 1.0f });
                dl.AddRoundedRect(b.Min, b.Max, bg);

                const UIColor brd = theme.GetToken("Border", { 0.15f, 0.17f, 0.23f, 1.0f });
                const UIColor dot{ brd.r, brd.g, brd.b, 0.55f };
                constexpr float kStep = 24.0f;
                for (float y = std::floor(b.Min.y / kStep) * kStep + kStep; y < b.Max.y; y += kStep)
                {
                    for (float x = std::floor(b.Min.x / kStep) * kStep + kStep; x < b.Max.x; x += kStep)
                        dl.AddRoundedRect({ x - 0.9f, y - 0.9f }, { x + 0.9f, y + 0.9f }, dot, glm::vec4(0.9f));
                }
            }
        };

        void StageDotGridBackdrop::HashState(UIStateHasher& h) const { UIElement::HashState(h); }

        // Interactive 3x3 visual Anchor Preset grid (Godot / Unity / Noesis style) for Canvas children.
        class AnchorGridWidget : public UIElement
        {
        public:
            NOXUI_STATE_HASH(AnchorGridWidget)
            explicit AnchorGridWidget(std::function<void(UIAnchorPreset)> onPick)
                : m_OnPick(std::move(onPick))
            {
                HitTestMode = UIHitTestMode::Self;
                WidthMode = UISizeMode::Fixed;
                HeightMode = UISizeMode::Fixed;
                FixedSize = { 96.0f, 68.0f };
            }

            UIAnchorPreset Current = UIAnchorPreset::TopLeft;

            bool OnPointerUp(const UIPointerEvent& e) override
            {
                if (e.Button != UIMouseButton::Left)
                    return false;
                const UIRect& b = GetBounds();
                // Right strip = FullRect
                if (e.Position.x >= b.Max.x - 24.0f)
                {
                    Current = UIAnchorPreset::FullRect;
                    if (m_OnPick) m_OnPick(Current);
                    return true;
                }
                const float gx = std::clamp((e.Position.x - b.Min.x) / 66.0f, 0.0f, 0.999f);
                const float gy = std::clamp((e.Position.y - b.Min.y) / b.Height(), 0.0f, 0.999f);
                const int col = static_cast<int>(gx * 3.0f);
                const int row = static_cast<int>(gy * 3.0f);
                static constexpr UIAnchorPreset kGrid[3][3] = {
                    { UIAnchorPreset::TopLeft,    UIAnchorPreset::TopCenter,    UIAnchorPreset::TopRight },
                    { UIAnchorPreset::CenterLeft, UIAnchorPreset::Center,       UIAnchorPreset::CenterRight },
                    { UIAnchorPreset::BottomLeft, UIAnchorPreset::BottomCenter, UIAnchorPreset::BottomRight }
                };
                Current = kGrid[row][col];
                if (m_OnPick) m_OnPick(Current);
                return true;
            }

        protected:
            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                const UIColor surf = theme.GetToken("Surface1");
                const UIColor brd = theme.GetToken("Border");
                const UIColor accent = theme.GetToken("Accent");
                const UIColor muted = theme.GetToken("TextMuted");

                const UIRect gridRect{ b.Min, { b.Min.x + 66.0f, b.Max.y } };
                dl.AddRoundedRect(gridRect.Min, gridRect.Max, surf, glm::vec4(4.0f), 1.0f, brd);

                static constexpr UIAnchorPreset kGrid[3][3] = {
                    { UIAnchorPreset::TopLeft,    UIAnchorPreset::TopCenter,    UIAnchorPreset::TopRight },
                    { UIAnchorPreset::CenterLeft, UIAnchorPreset::Center,       UIAnchorPreset::CenterRight },
                    { UIAnchorPreset::BottomLeft, UIAnchorPreset::BottomCenter, UIAnchorPreset::BottomRight }
                };
                const float cellW = gridRect.Width() / 3.0f;
                const float cellH = gridRect.Height() / 3.0f;
                for (int r = 0; r < 3; ++r)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        const UIVec2 pt{ gridRect.Min.x + (c + 0.5f) * cellW, gridRect.Min.y + (r + 0.5f) * cellH };
                        const bool active = (Current == kGrid[r][c]);
                        const float rad = active ? 4.0f : 2.6f;
                        dl.AddRoundedRect(pt - UIVec2(rad), pt + UIVec2(rad), active ? accent : muted, glm::vec4(rad));
                    }
                }

                const UIRect fullBtn{ { b.Min.x + 72.0f, b.Min.y }, b.Max };
                const bool isFull = (Current == UIAnchorPreset::FullRect);
                dl.AddRoundedRect(fullBtn.Min, fullBtn.Max, isFull ? UIColor{ accent.r, accent.g, accent.b, 0.25f } : surf,
                                  glm::vec4(4.0f), 1.0f, isFull ? accent : brd);
                dl.AddRoundedRect(fullBtn.Min + UIVec2(5.0f, 12.0f), fullBtn.Max - UIVec2(5.0f, 12.0f),
                                  { 0, 0, 0, 0 }, glm::vec4(1.5f), 1.2f, isFull ? accent : muted);
            }

        private:
            std::function<void(UIAnchorPreset)> m_OnPick;
        };

        void AnchorGridWidget::HashState(UIStateHasher& h) const { UIElement::HashState(h); h(Current); }

        // Zoom-accurate interactive Stage overlay with 8 resize handles, hover outline, and Smart Snap Guides.
        class EditorStageOverlay : public UIElement
        {
        public:
            NOXUI_STATE_HASH(EditorStageOverlay)
            enum class Handle : int8_t { None = -1, NW = 0, N, NE, E, SE, S, SW, W, Move, Pan };

            EditorStageOverlay(
                UIElement* docRoot,
                UIElement* artboardFrame,
                WeakRef<UIElement>* selectedPtr,
                UIVec2* panPtr,
                float* zoomPtr,
                std::function<void(UIElement*)> onSelect,
                std::function<void()> onBeforeMutate,
                std::function<void()> onAfterMutate)
                : m_DocRoot(docRoot)
                , m_ArtboardFrame(artboardFrame)
                , m_SelectedPtr(selectedPtr)
                , m_PanPtr(panPtr)
                , m_ZoomPtr(zoomPtr)
                , m_OnSelect(std::move(onSelect))
                , m_OnBeforeMutate(std::move(onBeforeMutate))
                , m_OnAfterMutate(std::move(onAfterMutate))
            {
                HitTestMode = UIHitTestMode::Self;
                DrawBackground = false;
                WidthMode = UISizeMode::Fill;
                HeightMode = UISizeMode::Fill;
            }

            void SetDocRoot(UIElement* docRoot) { m_DocRoot = docRoot; }

            // Converts a screen-space point to un-transformed artboard layout space.
            UIVec2 ScreenToLayout(const UIVec2& screenPt) const
            {
                if (!m_ArtboardFrame)
                    return screenPt;
                const UIVec2 pivot = m_ArtboardFrame->GetBounds().Center();
                const UIVec2 pan = m_PanPtr ? *m_PanPtr : UIVec2(0.0f);
                const float zoom = (m_ZoomPtr && *m_ZoomPtr > 0.1f) ? *m_ZoomPtr : 1.0f;
                return pivot + (screenPt - pan - pivot) / zoom;
            }

            // Converts an un-transformed layout rect to transformed screen space for gizmo rendering.
            UIRect LayoutToScreen(const UIRect& r) const
            {
                if (!m_ArtboardFrame)
                    return r;
                const UIVec2 pivot = m_ArtboardFrame->GetBounds().Center();
                const UIVec2 pan = m_PanPtr ? *m_PanPtr : UIVec2(0.0f);
                const float zoom = (m_ZoomPtr && *m_ZoomPtr > 0.1f) ? *m_ZoomPtr : 1.0f;
                return { pivot + (r.Min - pivot) * zoom + pan, pivot + (r.Max - pivot) * zoom + pan };
            }

            static UIElement* FindDeepestEditableAt(UIElement* node, const UIVec2& layoutPos)
            {
                if (!node || !node->IsPaintVisible())
                    return nullptr;
                const std::string_view tag = UIRegistry::Get().GetTagName(*node);
                if (IsContainerTag(tag))
                {
                    for (auto it = node->GetChildren().rbegin(); it != node->GetChildren().rend(); ++it)
                    {
                        if (UIElement* hit = FindDeepestEditableAt(it->get(), layoutPos))
                            return hit;
                    }
                }
                return node->GetBounds().Contains(layoutPos) ? node : nullptr;
            }

            bool OnPointerMove(const UIPointerEvent& e) override
            {
                m_SnapX = -1.0f;
                m_SnapY = -1.0f;

                if (m_ActiveHandle == Handle::Pan && m_PanPtr)
                {
                    *m_PanPtr = m_DragStartPan + (e.Position - m_DragStartMouse);
                    ApplyStageTransform();
                    return true;
                }
                if (m_ActiveHandle != Handle::None && m_SelectedPtr)
                {
                    Ref<UIElement> sel = m_SelectedPtr->Lock();
                    if (!sel) { m_ActiveHandle = Handle::None; return false; }
                    const float zoom = (m_ZoomPtr && *m_ZoomPtr > 0.1f) ? *m_ZoomPtr : 1.0f;
                    const UIVec2 delta = (e.Position - m_DragStartMouse) / zoom;

                    if (m_ActiveHandle == Handle::Move)
                    {
                        float offL = std::round(m_DragStartOffsets.Left + delta.x);
                        float offT = std::round(m_DragStartOffsets.Top + delta.y);
                        // Smart Snap to artboard center
                        if (m_ArtboardFrame)
                        {
                            const UIRect ab = m_ArtboardFrame->GetBounds();
                            const UIVec2 sz = sel->GetBounds().Size();
                            const float centerOffX = (ab.Width() - sz.x) * 0.5f;
                            const float centerOffY = (ab.Height() - sz.y) * 0.5f;
                            if (sel->AnchorMin.x == 0.0f && std::abs(offL - centerOffX) < 6.0f)
                            {
                                offL = std::round(centerOffX);
                                m_SnapX = ab.Center().x;
                            }
                            if (sel->AnchorMin.y == 0.0f && std::abs(offT - centerOffY) < 6.0f)
                            {
                                offT = std::round(centerOffY);
                                m_SnapY = ab.Center().y;
                            }
                        }
                        sel->AnchorOffsets.Left = offL;
                        sel->AnchorOffsets.Top = offT;
                        return true;
                    }

                    float newW = m_DragStartSize.x;
                    float newH = m_DragStartSize.y;
                    float newOffL = m_DragStartOffsets.Left;
                    float newOffT = m_DragStartOffsets.Top;
                    const bool isCanvasChild = sel->GetParent() && dynamic_cast<UICanvas*>(sel->GetParent()) != nullptr;

                    const bool east  = (m_ActiveHandle == Handle::NE || m_ActiveHandle == Handle::E || m_ActiveHandle == Handle::SE);
                    const bool west  = (m_ActiveHandle == Handle::NW || m_ActiveHandle == Handle::W || m_ActiveHandle == Handle::SW);
                    const bool south = (m_ActiveHandle == Handle::SE || m_ActiveHandle == Handle::S || m_ActiveHandle == Handle::SW);
                    const bool north = (m_ActiveHandle == Handle::NW || m_ActiveHandle == Handle::N || m_ActiveHandle == Handle::NE);

                    if (east)  newW = std::max(16.0f, std::round(m_DragStartSize.x + delta.x));
                    if (west)  { newW = std::max(16.0f, std::round(m_DragStartSize.x - delta.x)); if (isCanvasChild) newOffL = std::round(m_DragStartOffsets.Left + (m_DragStartSize.x - newW)); }
                    if (south) newH = std::max(16.0f, std::round(m_DragStartSize.y + delta.y));
                    if (north) { newH = std::max(16.0f, std::round(m_DragStartSize.y - delta.y)); if (isCanvasChild) newOffT = std::round(m_DragStartOffsets.Top + (m_DragStartSize.y - newH)); }

                    sel->WidthMode = UISizeMode::Fixed;
                    sel->HeightMode = UISizeMode::Fixed;
                    sel->FixedSize = { newW, newH };
                    if (isCanvasChild) { sel->AnchorOffsets.Left = newOffL; sel->AnchorOffsets.Top = newOffT; }
                    return true;
                }

                if (m_DocRoot)
                    m_Hovered = WeakRef<UIElement>(FindDeepestEditableAt(m_DocRoot, ScreenToLayout(e.Position)));
                return false;
            }

            bool OnPointerDown(const UIPointerEvent& e) override
            {
                if (e.Button == UIMouseButton::Middle || e.Button == UIMouseButton::Right)
                {
                    if (m_PanPtr)
                    {
                        m_ActiveHandle = Handle::Pan;
                        m_DragStartMouse = e.Position;
                        m_DragStartPan = *m_PanPtr;
                        return true;
                    }
                }
                if (e.Button != UIMouseButton::Left)
                    return false;

                if (UIContext* ctx = UIContext::GetCurrent())
                    ctx->CancelPendingDrag();

                // 1. Check 8 resize handles in screen space
                if (m_SelectedPtr)
                {
                    if (Ref<UIElement> sel = m_SelectedPtr->Lock(); sel && sel.get() != m_DocRoot)
                    {
                        const UIRect sb = LayoutToScreen(sel->GetBounds());
                        const Handle h = HitTestHandle(sb, e.Position);
                        if (h != Handle::None)
                        {
                            if (m_OnBeforeMutate) m_OnBeforeMutate();
                            m_ActiveHandle = h;
                            m_DragStartMouse = e.Position;
                            m_DragStartSize = sel->GetBounds().Size();
                            m_DragStartOffsets = sel->AnchorOffsets;
                            return true;
                        }
                    }
                }

                // 2. Zoom-accurate widget picking
                UIElement* picked = m_DocRoot ? FindDeepestEditableAt(m_DocRoot, ScreenToLayout(e.Position)) : nullptr;
                if (m_OnSelect)
                    m_OnSelect(picked);

                if (picked && picked != m_DocRoot && picked->GetParent() && dynamic_cast<UICanvas*>(picked->GetParent()) != nullptr)
                {
                    if (m_OnBeforeMutate) m_OnBeforeMutate();
                    m_ActiveHandle = Handle::Move;
                    m_DragStartMouse = e.Position;
                    m_DragStartSize = picked->GetBounds().Size();
                    m_DragStartOffsets = picked->AnchorOffsets;
                }
                return true;
            }

            bool OnPointerUp(const UIPointerEvent& e) override
            {
                m_SnapX = -1.0f;
                m_SnapY = -1.0f;
                if (m_ActiveHandle != Handle::None)
                {
                    const bool mutated = (m_ActiveHandle != Handle::Pan);
                    m_ActiveHandle = Handle::None;
                    if (mutated && m_OnAfterMutate) m_OnAfterMutate();
                    return true;
                }
                return UIElement::OnPointerUp(e);
            }

            bool OnMouseWheel(const UIPointerEvent& e) override
            {
                if (m_ZoomPtr && std::abs(e.ScrollDelta.y) > 0.01f)
                {
                    const float factor = e.ScrollDelta.y > 0.0f ? 1.1f : (1.0f / 1.1f);
                    *m_ZoomPtr = std::clamp(*m_ZoomPtr * factor, 0.4f, 2.0f);
                    ApplyStageTransform();
                    return true;
                }
                return false;
            }

            void ApplyStageTransform()
            {
                if (!m_ArtboardFrame || !m_PanPtr || !m_ZoomPtr)
                    return;
                m_ArtboardFrame->RenderTransform.Translate = *m_PanPtr;
                m_ArtboardFrame->RenderTransform.Scale = { *m_ZoomPtr, *m_ZoomPtr };
                m_ArtboardFrame->RenderTransform.Pivot = { 0.5f, 0.5f };
            }

        protected:
            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                const UIRect stage = GetBounds();
                const UIColor accent = theme.GetToken("Accent", { 0.231f, 0.510f, 0.965f, 1.0f });
                const UIColor muted = theme.GetToken("TextMuted", { 0.52f, 0.56f, 0.65f, 1.0f });

                if (m_ArtboardFrame)
                {
                    const UIRect ab = LayoutToScreen(m_ArtboardFrame->GetBounds());
                    char abText[64];
                    const int zoomPct = static_cast<int>(std::round((m_ZoomPtr ? *m_ZoomPtr : 1.0f) * 100.0f));
                    std::snprintf(abText, sizeof(abText), "%.0f x %.0f  •  %d%%",
                                  static_cast<double>(m_ArtboardFrame->GetBounds().Width()),
                                  static_cast<double>(m_ArtboardFrame->GetBounds().Height()), zoomPct);
                    const float ly = std::max(stage.Min.y + 6.0f, ab.Min.y - 20.0f);
                    const float lx = std::clamp(ab.Min.x, stage.Min.x + 10.0f, std::max(stage.Min.x + 10.0f, stage.Max.x - 160.0f));
                    dl.AddText(abText, nullptr, { lx, ly }, 11.5f, muted);

                    // Smart snap guides (magenta)
                    constexpr UIColor kSnap{ 0.957f, 0.247f, 0.369f, 0.9f };
                    if (m_SnapX >= 0.0f)
                    {
                        const UIRect line = LayoutToScreen({ { m_SnapX, m_ArtboardFrame->GetBounds().Min.y }, { m_SnapX, m_ArtboardFrame->GetBounds().Max.y } });
                        dl.AddRoundedRect({ line.Min.x - 0.5f, ab.Min.y }, { line.Min.x + 0.5f, ab.Max.y }, kSnap);
                    }
                    if (m_SnapY >= 0.0f)
                    {
                        const UIRect line = LayoutToScreen({ { m_ArtboardFrame->GetBounds().Min.x, m_SnapY }, { m_ArtboardFrame->GetBounds().Max.x, m_SnapY } });
                        dl.AddRoundedRect({ ab.Min.x, line.Min.y - 0.5f }, { ab.Max.x, line.Min.y + 0.5f }, kSnap);
                    }
                }

                Ref<UIElement> sel = m_SelectedPtr ? m_SelectedPtr->Lock() : nullptr;
                if (Ref<UIElement> hov = m_Hovered.Lock(); hov && hov != sel)
                {
                    const UIRect hb = LayoutToScreen(hov->GetBounds());
                    if (hb.Width() > 0.0f && hb.Height() > 0.0f)
                        dl.AddRoundedRect(hb.Min, hb.Max, { 0, 0, 0, 0 }, glm::vec4(0.0f), 1.0f, { accent.r, accent.g, accent.b, 0.50f });
                }

                if (!sel)
                    return;
                const UIRect sb = LayoutToScreen(sel->GetBounds());
                if (sb.Width() <= 0.0f || sb.Height() <= 0.0f)
                    return;

                dl.AddRoundedRect(sb.Min, sb.Max, { 0, 0, 0, 0 }, glm::vec4(0.0f), 1.5f, accent);

                if (sel.get() != m_DocRoot)
                {
                    for (int i = 0; i < 8; ++i)
                    {
                        const UIVec2 pt = HandlePos(sb, static_cast<Handle>(i));
                        constexpr float kR = 3.5f;
                        dl.AddRoundedRect(pt - UIVec2(kR), pt + UIVec2(kR), { 1, 1, 1, 1 }, glm::vec4(1.0f), 1.2f, accent);
                    }
                }

                const std::string_view tag = UIRegistry::Get().GetTagName(*sel);
                char badge[128];
                if (!sel->Name.empty())
                    std::snprintf(badge, sizeof(badge), "%.*s #%s  %.0fx%.0f", static_cast<int>(tag.size()), tag.data(), sel->Name.c_str(),
                                  static_cast<double>(sel->GetBounds().Width()), static_cast<double>(sel->GetBounds().Height()));
                else
                    std::snprintf(badge, sizeof(badge), "%.*s  %.0fx%.0f", static_cast<int>(tag.size()), tag.data(),
                                  static_cast<double>(sel->GetBounds().Width()), static_cast<double>(sel->GetBounds().Height()));

                constexpr float kFont = 11.5f;
                const UIVec2 ts = UILabel::MeasureText(badge, nullptr, kFont);
                const float bw = ts.x + 12.0f;
                const float bh = 19.0f;
                const float bx = std::clamp(sb.Min.x, stage.Min.x + 6.0f, std::max(stage.Min.x + 6.0f, stage.Max.x - bw - 6.0f));
                float by = sb.Min.y - bh - 4.0f;
                if (by < stage.Min.y + 4.0f)
                    by = std::clamp(sb.Min.y + 4.0f, stage.Min.y + 4.0f, std::max(stage.Min.y + 4.0f, stage.Max.y - bh - 4.0f));

                dl.AddRoundedRect({ bx, by }, { bx + bw, by + bh }, accent, glm::vec4(3.0f));
                dl.AddText(badge, nullptr, { bx + 6.0f, by + 2.5f }, kFont, { 1, 1, 1, 1 });
            }

        private:
            static UIVec2 HandlePos(const UIRect& r, Handle h)
            {
                const float cx = (r.Min.x + r.Max.x) * 0.5f;
                const float cy = (r.Min.y + r.Max.y) * 0.5f;
                switch (h)
                {
                case Handle::NW: return { r.Min.x, r.Min.y };
                case Handle::N:  return { cx,      r.Min.y };
                case Handle::NE: return { r.Max.x, r.Min.y };
                case Handle::E:  return { r.Max.x, cy      };
                case Handle::SE: return { r.Max.x, r.Max.y };
                case Handle::S:  return { cx,      r.Max.y };
                case Handle::SW: return { r.Min.x, r.Max.y };
                case Handle::W:  return { r.Min.x, cy      };
                default:         return { cx, cy };
                }
            }

            static Handle HitTestHandle(const UIRect& r, const UIVec2& p)
            {
                for (int i = 0; i < 8; ++i)
                {
                    const UIVec2 hp = HandlePos(r, static_cast<Handle>(i));
                    if (std::abs(p.x - hp.x) <= 6.0f && std::abs(p.y - hp.y) <= 6.0f)
                        return static_cast<Handle>(i);
                }
                return Handle::None;
            }

            UIElement* m_DocRoot = nullptr;
            UIElement* m_ArtboardFrame = nullptr;
            WeakRef<UIElement>* m_SelectedPtr = nullptr;
            UIVec2* m_PanPtr = nullptr;
            float* m_ZoomPtr = nullptr;
            std::function<void(UIElement*)> m_OnSelect;
            std::function<void()> m_OnBeforeMutate;
            std::function<void()> m_OnAfterMutate;

            WeakRef<UIElement> m_Hovered;
            Handle m_ActiveHandle = Handle::None;
            UIVec2 m_DragStartMouse{ 0.0f, 0.0f };
            UIVec2 m_DragStartSize{ 0.0f, 0.0f };
            UIVec2 m_DragStartPan{ 0.0f, 0.0f };
            UIThickness m_DragStartOffsets{};
            float m_SnapX = -1.0f;
            float m_SnapY = -1.0f;
        };

        void EditorStageOverlay::HashState(UIStateHasher& h) const
        {
            UIElement::HashState(h);
            Ref<UIElement> sel = m_SelectedPtr ? m_SelectedPtr->Lock() : nullptr;
            Ref<UIElement> hov = m_Hovered.Lock();
            h(static_cast<const void*>(m_DocRoot), static_cast<const void*>(sel.get()), static_cast<const void*>(hov.get()), m_ActiveHandle, m_SnapX, m_SnapY);
            if (sel) h(sel->GetBounds(), sel->Name);
            if (hov) h(hov->GetBounds());
            if (m_PanPtr) h(*m_PanPtr);
            if (m_ZoomPtr) h(*m_ZoomPtr);
        }

        constexpr const char* kTemplates[] = {
            // 0: Settings Screen
            R"(
<DockPanel Name="SettingsScreen" Padding="20" Spacing="12">
    <HStack Name="Header" Dock="Top" Spacing="8" Padding="12, 8" Bg="$Surface1" Radius="6">
        <Label Name="Title" Text="Game Settings" FontSize="18" />
        <Spacer />
        <Badge Text="v1.0" />
        <Button Name="ApplyBtn" Text="Apply" Classes="primary compact" />
    </HStack>
    <Grid Name="ControlsGrid" Columns="Auto, *" Gap="12" AutoFlow="true" Padding="16" Bg="$Surface1" Radius="6">
        <Label Text="Master Volume" VAlign="Center" />
        <Slider Name="VolumeSlider" Value="0.75" Min="0" Max="1" />
        <Label Text="Player Name" VAlign="Center" />
        <TextInput Name="PlayerName" Text="Commander" Placeholder="Enter name..." />
        <Label Text="Enable Bloom" VAlign="Center" />
        <ToggleSwitch Name="BloomToggle" Checked="true" />
        <Label Text="Render Scale" VAlign="Center" />
        <ProgressBar Name="QualityBar" Progress="0.65" />
    </Grid>
</DockPanel>
)",
            // 1: Game HUD
            R"(
<Canvas Name="GameHUD">
    <VStack Name="HealthBox" Anchor="TopLeft" Margin="16" Padding="12" Spacing="6" Width="230" Bg="$Surface1" Radius="8">
        <HStack Spacing="6">
            <Label Text="HEALTH" FontSize="12" />
            <Spacer />
            <Badge Text="LVL 12" />
        </HStack>
        <ProgressBar Name="HpBar" Progress="0.82" />
    </VStack>
    <HStack Name="ActionBar" Anchor="BottomCenter" Margin="16" Padding="8" Spacing="8" Bg="$Surface1" Radius="8">
        <Button Text="1: Attack" Classes="primary compact" />
        <Button Text="2: Shield" Classes="compact" />
        <Button Text="3: Heal" Classes="success compact" />
    </HStack>
</Canvas>
)",
            // 2: Login Card
            R"(
<Overlay Name="LoginScreen">
    <VStack Name="LoginCard" HAlign="Center" VAlign="Center" Width="320" Padding="22" Spacing="12" Bg="$Surface1" Radius="10">
        <Label Text="Sign In" FontSize="20" HAlign="Center" />
        <TextInput Name="EmailInput" Placeholder="Email address" />
        <TextInput Name="PassInput" Placeholder="Password" />
        <CheckBox Name="RememberBox" Label="Remember me" Checked="true" />
        <Button Name="SignInBtn" Text="Continue" Classes="primary" />
    </VStack>
</Overlay>
)",
            // 3: Blank Canvas
            R"(<Canvas Name="BlankCanvas" />)"
        };
    }

    UIEditorWorkspace::UIEditorWorkspace(UIContext* context)
        : m_Context(context)
    {
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        StyleClass = "Background";
        DrawBackground = true;
        Focusable = true;
        BuildChrome();
        LoadTemplate(0);
    }

    void UIEditorWorkspace::BuildChrome()
    {
        auto rootDock = MakeUI<UIDockPanel>(true, 0.0f);
        rootDock->WidthMode = UISizeMode::Fill;
        rootDock->HeightMode = UISizeMode::Fill;

        // =====================================================================
        // 1. Sleek 38px Top Bar
        // =====================================================================
        auto topBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
        topBar->Dock = UIDock::Top;
        topBar->HeightMode = UISizeMode::Fixed;
        topBar->FixedSize = { 0.0f, 38.0f };
        topBar->StyleClass = "TopBar";
        topBar->DrawBackground = true;
        topBar->Padding = UIThickness::Symmetric(10.0f, 5.0f);

        auto brand = MakeUI<UIBadge>("NOX STUDIO");
        brand->VAlign = UIAlignment::Center;
        topBar->AddChild(brand);

        auto tplDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "Settings", "Game HUD", "Login Card", "Blank Canvas" }, 0,
            [this](int idx) { LoadTemplate(idx); });
        tplDrop->WidthMode = UISizeMode::Fixed;
        tplDrop->FixedSize = { 126.0f, 26.0f };
        tplDrop->VAlign = UIAlignment::Center;
        topBar->AddChild(tplDrop);

        m_PathInput = MakeUI<UITextInput>(m_CurrentPath.string(), "screen.nui");
        m_PathInput->WidthMode = UISizeMode::Fixed;
        m_PathInput->FixedSize = { 140.0f, 26.0f };
        m_PathInput->VAlign = UIAlignment::Center;
        topBar->AddChild(m_PathInput);

        auto loadBtn = MakeUI<UIButton>("Load", [this]() { LoadDocument(m_PathInput->Text); });
        loadBtn->StyleClasses.push_back("compact");
        loadBtn->VAlign = UIAlignment::Center;
        topBar->AddChild(loadBtn);

        topBar->AddChild(MakeUI<UISpacer>(1.0f));

        // Center Segmented Mode Switcher: [ Design | Code | Play ]
        auto modePill = MakeUI<UIStackBox>(UIOrientation::Horizontal, 2.0f);
        modePill->DrawBackground = true;
        modePill->InlineStyle.FillToken = "$Background";
        modePill->InlineStyle.CornerRadius = UICornerRadius::All(5.0f);
        modePill->Padding = UIThickness::All(2.0f);
        modePill->VAlign = UIAlignment::Center;

        m_DesignTabBtn = MakeUI<UIButton>("Design", [this]() { SetViewMode(EditorViewMode::Design); });
        m_CodeTabBtn   = MakeUI<UIButton>("Code",   [this]() { SetViewMode(EditorViewMode::Code); });
        m_PlayTabBtn   = MakeUI<UIButton>("Play",   [this]() { SetViewMode(EditorViewMode::Play); });
        for (auto* b : { m_DesignTabBtn.get(), m_CodeTabBtn.get(), m_PlayTabBtn.get() })
            b->StyleClasses.push_back("compact");
        m_DesignTabBtn->StyleVariant = "primary";
        modePill->AddChild(m_DesignTabBtn);
        modePill->AddChild(m_CodeTabBtn);
        modePill->AddChild(m_PlayTabBtn);
        topBar->AddChild(modePill);

        topBar->AddChild(MakeUI<UISpacer>(1.0f));

        // Artboard preset + Reset View
        auto artDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "800 x 520", "1280 x 720", "Phone 390", "Fill Stage" }, 0,
            [this](int idx)
            {
                if (idx == 0) SetArtboardSize(800, 520, "800x520");
                else if (idx == 1) SetArtboardSize(1280, 720, "1280x720");
                else if (idx == 2) SetArtboardSize(390, 680, "390x680");
                else SetArtboardSize(0, 0, "Fill");
            });
        artDrop->WidthMode = UISizeMode::Fixed;
        artDrop->FixedSize = { 108.0f, 26.0f };
        artDrop->VAlign = UIAlignment::Center;
        topBar->AddChild(artDrop);

        auto addIconBtn = [&](EditorIcon ic, const char* tip, std::function<void()> fn) -> Ref<StudioIconButton>
        {
            auto b = MakeUI<StudioIconButton>(ic, tip, std::move(fn));
            b->VAlign = UIAlignment::Center;
            topBar->AddChild(b);
            return b;
        };

        addIconBtn(EditorIcon::ResetView, "Reset Pan & Zoom", [this]()
        {
            m_StagePan = { 0.0f, 0.0f };
            m_StageZoom = 1.0f;
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get()))
                ov->ApplyStageTransform();
        });
        addIconBtn(EditorIcon::Undo, "Undo (Ctrl+Z)", [this]() { Undo(); });
        addIconBtn(EditorIcon::Redo, "Redo (Ctrl+Y)", [this]() { Redo(); });
        addIconBtn(EditorIcon::Save, "Save .nui XML (Ctrl+S)", [this]() { SaveDocument(m_PathInput->Text); });
        addIconBtn(EditorIcon::Cook, "Cook .nuib Binary", [this]()
        {
            std::filesystem::path p(m_PathInput->Text);
            p.replace_extension(".nuib");
            CookDocument(p);
        });
        m_ThemeBtn = addIconBtn(EditorIcon::Sun, "Toggle Dark / Light Theme", [this]() { SetLightTheme(!m_LightTheme); });

        rootDock->AddChild(topBar);

        // =====================================================================
        // 2. Compact 24px Bottom Status Bar
        // =====================================================================
        auto statusBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        statusBar->Dock = UIDock::Bottom;
        statusBar->HeightMode = UISizeMode::Fixed;
        statusBar->FixedSize = { 0.0f, 24.0f };
        statusBar->StyleClass = "Surface";
        statusBar->DrawBackground = true;
        statusBar->Padding = UIThickness::Symmetric(10.0f, 3.0f);

        m_BreadcrumbLabel = MakeUI<UILabel>("SettingsScreen", 11.5f);
        m_BreadcrumbLabel->VAlign = UIAlignment::Center;
        statusBar->AddChild(m_BreadcrumbLabel);
        statusBar->AddChild(MakeUI<UISpacer>(1.0f));

        m_StatusLabel = MakeUI<UILabel>("Left-click: Select  •  Drag handles: Resize  •  Right-drag: Pan  •  Scroll: Zoom", 11.5f);
        m_StatusLabel->VAlign = UIAlignment::Center;
        m_StatusLabel->InlineStyle.TextToken = "$TextMuted";
        statusBar->AddChild(m_StatusLabel);
        rootDock->AddChild(statusBar);

        // =====================================================================
        // 3. Left Panel (Tabbed: [ Layers | Insert ])
        // =====================================================================
        auto leftPanel = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        leftPanel->WidthMode = UISizeMode::Fill;
        leftPanel->HeightMode = UISizeMode::Fill;
        leftPanel->StyleClass = "Panel";
        leftPanel->DrawBackground = true;
        leftPanel->Padding = UIThickness::All(8.0f);

        auto leftTabs = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        m_LayersTabBtn = MakeUI<UIButton>("Layers", [this]() { SetLeftTab(0); });
        m_InsertTabBtn = MakeUI<UIButton>("Insert", [this]() { SetLeftTab(1); });
        m_LayersTabBtn->WidthMode = UISizeMode::Fill; m_LayersTabBtn->StyleClasses.push_back("compact"); m_LayersTabBtn->StyleVariant = "primary";
        m_InsertTabBtn->WidthMode = UISizeMode::Fill; m_InsertTabBtn->StyleClasses.push_back("compact");
        leftTabs->AddChild(m_LayersTabBtn);
        leftTabs->AddChild(m_InsertTabBtn);
        leftPanel->AddChild(leftTabs);

        // 3A. Layers Pane (real UITreeView + icon action strip + filter)
        auto layersPane = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        layersPane->WidthMode = UISizeMode::Fill;
        layersPane->HeightMode = UISizeMode::Fill;

        auto filterRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        auto filterInput = MakeUI<UITextInput>("", "Filter layers...");
        filterInput->WidthMode = UISizeMode::Fill;
        filterInput->OnChanged = [this](const std::string& q) { m_LayerFilter = q; RebuildHierarchy(); };
        filterRow->AddChild(filterInput);
        filterRow->AddChild(MakeUI<StudioIconButton>(EditorIcon::Duplicate, "Duplicate (Ctrl+D)", [this]() { DuplicateSelected(); }));
        filterRow->AddChild(MakeUI<StudioIconButton>(EditorIcon::Trash, "Delete (Del)", [this]() { DeleteSelected(); }));
        layersPane->AddChild(filterRow);

        m_TreeView = MakeUI<UITreeView>();
        m_TreeView->WidthMode = UISizeMode::Fill;
        m_TreeView->HeightMode = UISizeMode::Fill;
        m_TreeView->RowHeight = 24.0f;
        m_TreeView->OnSelect = [this](uint64_t id)
        {
            if (auto it = m_TreeNodeMap.find(id); it != m_TreeNodeMap.end())
                if (Ref<UIElement> el = it->second.Lock())
                    SelectElement(el.get());
        };
        m_TreeView->OnToggleVisibility = [this](uint64_t id, bool vis)
        {
            if (auto it = m_TreeNodeMap.find(id); it != m_TreeNodeMap.end())
            {
                if (Ref<UIElement> el = it->second.Lock())
                {
                    PushUndoSnapshot();
                    el->Visibility = vis ? UIVisibility::Visible : UIVisibility::Hidden;
                    RebuildHierarchy();
                    RebuildInspector();
                }
            }
        };
        m_TreeView->OnRename = [this](uint64_t id, const std::string& newName)
        {
            if (auto it = m_TreeNodeMap.find(id); it != m_TreeNodeMap.end())
            {
                if (Ref<UIElement> el = it->second.Lock())
                {
                    PushUndoSnapshot();
                    el->Name = newName;
                    RebuildHierarchy();
                    RebuildInspector();
                }
            }
        };
        m_TreeView->OnDeleteRequested = [this]() { DeleteSelected(); };
        layersPane->AddChild(m_TreeView);
        m_LayersPane = layersPane;
        leftPanel->AddChild(m_LayersPane);

        // 3B. Insert Pane (Categorized 2-column Icon Tiles)
        auto insertScroll = MakeUI<UIScrollView>();
        insertScroll->WidthMode = UISizeMode::Fill;
        insertScroll->HeightMode = UISizeMode::Fill;
        insertScroll->Visible = false;

        auto insertStack = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        insertStack->WidthMode = UISizeMode::Fill;

        auto addTileGroup = [&](const char* heading, std::initializer_list<std::pair<EditorIcon, const char*>> items)
        {
            auto lbl = MakeUI<UILabel>(heading, 11.0f);
            lbl->InlineStyle.TextToken = "$TextMuted";
            insertStack->AddChild(lbl);

            auto grid = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 5.0f, 5.0f);
            grid->AutoFlow = true;
            grid->WidthMode = UISizeMode::Fill;
            for (const auto& [ic, tag] : items)
            {
                grid->AddChild(MakeUI<PaletteTileButton>(ic, tag, [this, t = std::string(tag)]()
                {
                    AddWidgetToSelected(t);
                    SetLeftTab(0); // jump back to Layers to see it in tree
                }));
            }
            insertStack->AddChild(grid);
        };

        addTileGroup("LAYOUTS", {
            { EditorIcon::LayoutVStack,  "VStack" },
            { EditorIcon::LayoutHStack,  "HStack" },
            { EditorIcon::LayoutGrid,    "Grid" },
            { EditorIcon::LayoutDock,    "DockPanel" },
            { EditorIcon::LayoutCanvas,  "Canvas" },
            { EditorIcon::LayoutOverlay, "Overlay" },
            { EditorIcon::LayoutVStack,  "ScrollView" },
            { EditorIcon::AlignStretchH, "Spacer" }
        });
        addTileGroup("CONTROLS", {
            { EditorIcon::WidgetLabel,    "Label" },
            { EditorIcon::WidgetButton,   "Button" },
            { EditorIcon::WidgetInput,    "TextInput" },
            { EditorIcon::WidgetSlider,   "Slider" },
            { EditorIcon::WidgetToggle,   "ToggleSwitch" },
            { EditorIcon::WidgetCheck,    "CheckBox" },
            { EditorIcon::WidgetProgress, "ProgressBar" },
            { EditorIcon::WidgetBadge,    "Badge" }
        });

        insertScroll->AddChild(insertStack);
        m_InsertPane = insertScroll;
        leftPanel->AddChild(m_InsertPane);

        // =====================================================================
        // 4. Center Stage (Dot Grid + Artboard + Gizmo Overlay | Code View)
        // =====================================================================
        m_CenterStack = MakeUI<UIOverlayBox>();
        m_CenterStack->WidthMode = UISizeMode::Fill;
        m_CenterStack->HeightMode = UISizeMode::Fill;

        m_StageContainer = MakeUI<UIOverlayBox>();
        m_StageContainer->WidthMode = UISizeMode::Fill;
        m_StageContainer->HeightMode = UISizeMode::Fill;
        m_StageContainer->ClipChildren = true;
        m_StageContainer->AddChild(MakeUI<StageDotGridBackdrop>());

        m_ArtboardFrame = MakeUI<UIElement>();
        m_ArtboardFrame->WidthMode = UISizeMode::Fixed;
        m_ArtboardFrame->HeightMode = UISizeMode::Fixed;
        m_ArtboardFrame->FixedSize = m_ArtboardSize;
        m_ArtboardFrame->HAlign = UIAlignment::Center;
        m_ArtboardFrame->VAlign = UIAlignment::Center;
        m_ArtboardFrame->StyleClass = "Surface";
        m_ArtboardFrame->DrawBackground = true;
        m_ArtboardFrame->InlineStyle.BorderThickness = 1.0f;
        m_ArtboardFrame->InlineStyle.BorderToken = "$Border";
        m_ArtboardFrame->InlineStyle.ShadowBlur = 28.0f;
        m_ArtboardFrame->InlineStyle.ShadowColor = { 0.0f, 0.0f, 0.0f, 0.55f };
        m_ArtboardFrame->InlineStyle.ShadowOffset = { 0.0f, 10.0f };
        m_ArtboardFrame->ClipChildren = true;

        m_DocHost = MakeUI<UIOverlayBox>();
        m_DocHost->WidthMode = UISizeMode::Fill;
        m_DocHost->HeightMode = UISizeMode::Fill;
        m_ArtboardFrame->AddChild(m_DocHost);

        m_StageInteraction = MakeUI<EditorStageOverlay>(
            nullptr, m_ArtboardFrame.get(), &m_Selected, &m_StagePan, &m_StageZoom,
            [this](UIElement* picked) { SelectElement(picked); },
            [this]() { PushUndoSnapshot(); },
            [this]() { RebuildInspector(); });

        m_StageContainer->AddChild(m_ArtboardFrame);
        m_StageContainer->AddChild(m_StageInteraction);
        m_CenterStack->AddChild(m_StageContainer);

        // Live XML Code Pane (shown when ViewMode == Code)
        m_CodePane = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        m_CodePane->WidthMode = UISizeMode::Fill;
        m_CodePane->HeightMode = UISizeMode::Fill;
        m_CodePane->StyleClass = "Background";
        m_CodePane->DrawBackground = true;
        m_CodePane->Padding = UIThickness::All(12.0f);
        m_CodePane->Visible = false;

        auto codeHdr = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        codeHdr->AddChild(MakeUI<UILabel>("Live .nui XML Markup", 13.5f));
        codeHdr->AddChild(MakeUI<UISpacer>(1.0f));
        auto applyXmlBtn = MakeUI<UIButton>("Apply XML to Canvas", [this]()
        {
            if (!m_CodeEditor) return;
            std::string err;
            if (Ref<UIElement> parsed = UIMarkup::LoadXmlString(m_CodeEditor->Text, &err))
            {
                PushUndoSnapshot();
                AttachDocument(parsed);
                SetViewMode(EditorViewMode::Design);
                SetStatus("Applied XML changes to canvas.");
            }
            else
            {
                SetStatus("XML Error: " + err);
            }
        });
        applyXmlBtn->StyleVariant = "primary";
        applyXmlBtn->StyleClasses.push_back("compact");
        codeHdr->AddChild(applyXmlBtn);
        m_CodePane->AddChild(codeHdr);

        m_CodeEditor = MakeUI<UITextArea>();
        m_CodeEditor->WidthMode = UISizeMode::Fill;
        m_CodeEditor->HeightMode = UISizeMode::Fill;
        m_CodePane->AddChild(m_CodeEditor);
        m_CenterStack->AddChild(m_CodePane);

        // =====================================================================
        // 5. Right Panel (Tabbed: [ Design | Theme ])
        // =====================================================================
        auto rightPanel = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        rightPanel->WidthMode = UISizeMode::Fill;
        rightPanel->HeightMode = UISizeMode::Fill;
        rightPanel->StyleClass = "Panel";
        rightPanel->DrawBackground = true;
        rightPanel->Padding = UIThickness::All(8.0f);

        auto rightTabs = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        m_DesignInspTabBtn = MakeUI<UIButton>("Design", [this]() { SetRightTab(0); });
        m_ThemeInspTabBtn  = MakeUI<UIButton>("Theme",  [this]() { SetRightTab(1); });
        m_DesignInspTabBtn->WidthMode = UISizeMode::Fill; m_DesignInspTabBtn->StyleClasses.push_back("compact"); m_DesignInspTabBtn->StyleVariant = "primary";
        m_ThemeInspTabBtn->WidthMode = UISizeMode::Fill;  m_ThemeInspTabBtn->StyleClasses.push_back("compact");
        rightTabs->AddChild(m_DesignInspTabBtn);
        rightTabs->AddChild(m_ThemeInspTabBtn);
        rightPanel->AddChild(rightTabs);

        auto inspScroll = MakeUI<UIScrollView>();
        inspScroll->WidthMode = UISizeMode::Fill;
        inspScroll->HeightMode = UISizeMode::Fill;
        m_InspectorList = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        m_InspectorList->WidthMode = UISizeMode::Fill;
        inspScroll->AddChild(m_InspectorList);
        m_DesignInspPane = inspScroll;
        rightPanel->AddChild(m_DesignInspPane);

        auto themeScroll = MakeUI<UIScrollView>();
        themeScroll->WidthMode = UISizeMode::Fill;
        themeScroll->HeightMode = UISizeMode::Fill;
        themeScroll->Visible = false;
        m_ThemeList = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        m_ThemeList->WidthMode = UISizeMode::Fill;
        themeScroll->AddChild(m_ThemeList);
        m_ThemeInspPane = themeScroll;
        rightPanel->AddChild(m_ThemeInspPane);

        // =====================================================================
        // 6. Resizable 3-Pane Splitters (Left | Center | Right)
        // =====================================================================
        auto rightSplit = MakeUI<UISplitter>(UIOrientation::Horizontal, 0.74f);
        rightSplit->DividerThickness = 4.0f;
        rightSplit->MinPaneSize = 260.0f;
        rightSplit->SetPanes(m_CenterStack, rightPanel);

        auto mainSplit = MakeUI<UISplitter>(UIOrientation::Horizontal, 0.19f);
        mainSplit->DividerThickness = 4.0f;
        mainSplit->MinPaneSize = 210.0f;
        mainSplit->SetPanes(leftPanel, rightSplit);

        rootDock->AddChild(mainSplit);
        AddChild(rootDock);
        RebuildThemePanel();
    }

    void UIEditorWorkspace::SetLeftTab(int idx)
    {
        m_LeftTab = idx;
        if (m_LayersPane) m_LayersPane->Visible = (idx == 0);
        if (m_InsertPane) m_InsertPane->Visible = (idx == 1);
        if (m_LayersTabBtn) m_LayersTabBtn->StyleVariant = (idx == 0) ? "primary" : "";
        if (m_InsertTabBtn) m_InsertTabBtn->StyleVariant = (idx == 1) ? "primary" : "";
    }

    void UIEditorWorkspace::SetRightTab(int idx)
    {
        m_RightTab = idx;
        if (m_DesignInspPane) m_DesignInspPane->Visible = (idx == 0);
        if (m_ThemeInspPane)  m_ThemeInspPane->Visible  = (idx == 1);
        if (m_DesignInspTabBtn) m_DesignInspTabBtn->StyleVariant = (idx == 0) ? "primary" : "";
        if (m_ThemeInspTabBtn)  m_ThemeInspTabBtn->StyleVariant  = (idx == 1) ? "primary" : "";
        if (idx == 1)
            RebuildThemePanel();
    }

    void UIEditorWorkspace::SetViewMode(EditorViewMode mode)
    {
        m_ViewMode = mode;
        if (m_DesignTabBtn) m_DesignTabBtn->StyleVariant = (mode == EditorViewMode::Design) ? "primary" : "";
        if (m_CodeTabBtn)   m_CodeTabBtn->StyleVariant   = (mode == EditorViewMode::Code)   ? "primary" : "";
        if (m_PlayTabBtn)   m_PlayTabBtn->StyleVariant   = (mode == EditorViewMode::Play)   ? "primary" : "";

        if (m_StageContainer)   m_StageContainer->Visible   = (mode != EditorViewMode::Code);
        if (m_CodePane)         m_CodePane->Visible         = (mode == EditorViewMode::Code);
        if (m_StageInteraction) m_StageInteraction->Visible = (mode == EditorViewMode::Design);

        if (mode == EditorViewMode::Code)
            RefreshCodeView();
    }

    void UIEditorWorkspace::RefreshCodeView()
    {
        if (m_CodeEditor && m_DocRoot)
            m_CodeEditor->Text = UIMarkup::SaveXmlString(*m_DocRoot);
    }

    void UIEditorWorkspace::AttachDocument(const Ref<UIElement>& doc)
    {
        m_DocRoot = doc;
        if (m_DocRoot)
        {
            m_DocRoot->WidthMode = UISizeMode::Fill;
            m_DocRoot->HeightMode = UISizeMode::Fill;
        }
        m_DocHost->ClearChildren();
        if (m_DocRoot)
            m_DocHost->AddChild(m_DocRoot);
        if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get()))
            ov->SetDocRoot(m_DocRoot.get());
        SelectElement(m_DocRoot.get());
        if (m_ViewMode == EditorViewMode::Code)
            RefreshCodeView();
    }

    void UIEditorWorkspace::LoadTemplate(int templateIndex)
    {
        if (templateIndex < 0 || templateIndex >= static_cast<int>(std::size(kTemplates)))
            templateIndex = 0;
        m_UndoStack.clear();
        m_RedoStack.clear();
        std::string err;
        Ref<UIElement> doc = UIMarkup::LoadXmlString(kTemplates[templateIndex], &err);
        if (!doc)
            doc = MakeUI<UICanvas>();
        AttachDocument(doc);
        SetStatus("Loaded template.");
    }

    bool UIEditorWorkspace::LoadDocument(const std::filesystem::path& path)
    {
        std::string err;
        Ref<UIElement> loaded = UIMarkup::LoadUI(path, &err);
        if (!loaded) { SetStatus("Load failed: " + err); return false; }
        m_CurrentPath = path;
        m_UndoStack.clear();
        m_RedoStack.clear();
        AttachDocument(loaded);
        SetStatus("Loaded '" + path.string() + "'");
        return true;
    }

    bool UIEditorWorkspace::SaveDocument(const std::filesystem::path& path)
    {
        if (!m_DocRoot) return false;
        if (UIMarkup::SaveXmlFile(*m_DocRoot, path))
        {
            m_CurrentPath = path;
            SetStatus("Saved '" + path.string() + "'");
            return true;
        }
        SetStatus("Failed to save '" + path.string() + "'");
        return false;
    }

    bool UIEditorWorkspace::CookDocument(const std::filesystem::path& nuibPath)
    {
        if (!m_DocRoot) return false;
        std::vector<uint8_t> bytes;
        if (!UIMarkup::CookToBinary(*m_DocRoot, bytes)) return false;
        std::ofstream out(nuibPath, std::ios::binary);
        if (!out.is_open()) { SetStatus("Could not write '" + nuibPath.string() + "'"); return false; }
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        SetStatus("Cooked '" + nuibPath.string() + "' (" + std::to_string(bytes.size()) + " bytes)");
        return out.good();
    }

    void UIEditorWorkspace::PushUndoSnapshot()
    {
        if (!m_DocRoot) return;
        m_UndoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        if (m_UndoStack.size() > 40) m_UndoStack.erase(m_UndoStack.begin());
        m_RedoStack.clear();
    }

    void UIEditorWorkspace::Undo()
    {
        if (m_UndoStack.empty() || !m_DocRoot) return;
        m_RedoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        const std::string snap = std::move(m_UndoStack.back());
        m_UndoStack.pop_back();
        if (Ref<UIElement> restored = UIMarkup::LoadXmlString(snap)) AttachDocument(restored);
        SetStatus("Undo");
    }

    void UIEditorWorkspace::Redo()
    {
        if (m_RedoStack.empty() || !m_DocRoot) return;
        m_UndoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        const std::string snap = std::move(m_RedoStack.back());
        m_RedoStack.pop_back();
        if (Ref<UIElement> restored = UIMarkup::LoadXmlString(snap)) AttachDocument(restored);
        SetStatus("Redo");
    }

    bool UIEditorWorkspace::OnKeyDown(const UIKeyEvent& e)
    {
        const UIKey key = static_cast<UIKey>(e.KeyCode);
        const bool ctrl = (e.Modifiers & UIMod::Ctrl) != 0;
        if (ctrl && key == UIKey::Z) { Undo(); return true; }
        if (ctrl && key == UIKey::Y) { Redo(); return true; }
        if (ctrl && key == UIKey::D) { DuplicateSelected(); return true; }
        if (ctrl && key == UIKey::S) { SaveDocument(m_PathInput ? m_PathInput->Text : m_CurrentPath.string()); return true; }
        if (key == UIKey::Delete)    { DeleteSelected(); return true; }
        return UIElement::OnKeyDown(e);
    }

    void UIEditorWorkspace::SelectElement(UIElement* element)
    {
        m_Selected = WeakRef<UIElement>(element);

        // Update breadcrumb path (Root > Parent > Selected)
        if (m_BreadcrumbLabel)
        {
            std::vector<std::string> parts;
            for (UIElement* cur = element; cur != nullptr; cur = cur->GetParent())
            {
                const std::string_view tag = UIRegistry::Get().GetTagName(*cur);
                parts.push_back(cur->Name.empty() ? std::string(tag) : cur->Name);
                if (cur == m_DocRoot.get()) break;
            }
            std::string crumb;
            for (auto it = parts.rbegin(); it != parts.rend(); ++it)
            {
                if (!crumb.empty()) crumb += "  >  ";
                crumb += *it;
            }
            m_BreadcrumbLabel->Text = crumb.empty() ? "No selection" : crumb;
        }

        RebuildHierarchy();
        RebuildInspector();
    }

    void UIEditorWorkspace::SetLightTheme(bool light)
    {
        m_LightTheme = light;
        if (m_ThemeBtn) m_ThemeBtn->Icon = m_LightTheme ? EditorIcon::Moon : EditorIcon::Sun;
        Ref<UITheme> next = CreateStudioTheme(m_LightTheme);
        if (OnThemeChanged) OnThemeChanged(next);
        else if (UIContext* ctx = UIContext::GetCurrent()) ctx->SetTheme(next);
        RebuildThemePanel();
        SetStatus(m_LightTheme ? "Switched to Studio Light theme." : "Switched to Studio Dark theme.");
    }

    void UIEditorWorkspace::SetArtboardSize(float w, float h, const char* label)
    {
        m_ArtboardSize = { w, h };
        if (!m_ArtboardFrame) return;
        if (w <= 0.0f || h <= 0.0f)
        {
            m_ArtboardFrame->WidthMode = UISizeMode::Fill;
            m_ArtboardFrame->HeightMode = UISizeMode::Fill;
        }
        else
        {
            m_ArtboardFrame->WidthMode = UISizeMode::Fixed;
            m_ArtboardFrame->HeightMode = UISizeMode::Fixed;
            m_ArtboardFrame->FixedSize = { w, h };
        }
        SetStatus(std::string("Artboard: ") + label);
    }

    void UIEditorWorkspace::RebuildHierarchy()
    {
        if (!m_TreeView) return;
        m_TreeNodeMap.clear();
        if (!m_DocRoot) { m_TreeView->SetNodes({}); return; }

        const UIRegistry& reg = UIRegistry::Get();
        UIElement* sel = m_Selected.Lock().get();
        uint64_t selectedTreeId = 0;

        auto toLower = [](std::string_view sv)
        {
            std::string out;
            out.reserve(sv.size());
            for (char c : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            return out;
        };
        const std::string filterLow = toLower(m_LayerFilter);

        auto buildNode = [&](auto& self, UIElement* el) -> std::optional<UITreeNode>
        {
            const std::string_view tag = reg.GetTagName(*el);
            const bool isCont = IsContainerTag(tag);
            const uint64_t id = el->GetId();
            m_TreeNodeMap[id] = WeakRef<UIElement>(el);
            if (el == sel) selectedTreeId = id;

            UITreeNode node{};
            node.Id = id;
            node.Label = el->Name.empty() ? std::string(tag) : el->Name;
            node.Badge = std::string(tag);
            node.IsFolder = isCont;
            node.Expanded = true;
            node.HasVisibilityToggle = true;
            node.IsVisible = (el->Visibility == UIVisibility::Visible);
            node.IsVisibleInHierarchy = node.IsVisible;
            node.TagColor = isCont ? UIColor{ 0.231f, 0.510f, 0.965f, 1.0f } : UIColor{ 0.235f, 0.722f, 0.490f, 1.0f };

            if (isCont)
            {
                for (const auto& child : el->GetChildren())
                {
                    if (auto childNode = self(self, child.get()))
                        node.Children.push_back(std::move(*childNode));
                }
            }

            if (!filterLow.empty())
            {
                const bool selfMatch = toLower(node.Label).find(filterLow) != std::string::npos ||
                                       toLower(node.Badge).find(filterLow) != std::string::npos;
                if (!selfMatch && node.Children.empty())
                    return std::nullopt;
            }
            return node;
        };

        std::vector<UITreeNode> roots;
        if (auto rootNode = buildNode(buildNode, m_DocRoot.get()))
            roots.push_back(std::move(*rootNode));
        m_TreeView->SetNodes(std::move(roots));
        if (selectedTreeId != 0)
            m_TreeView->SetSelectedId(selectedTreeId);
    }

    void UIEditorWorkspace::RebuildInspector()
    {
        if (!m_InspectorList) return;
        m_InspectorList->ClearChildren();

        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel)
        {
            m_InspectorList->AddChild(MakeUI<UILabel>("Select a layer to inspect its properties.", 12.5f));
            return;
        }

        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        const UIRegistry& reg = UIRegistry::Get();
        const std::string_view tag = reg.GetTagName(*sel);
        WeakRef<UIElement> weakSel(sel);

        // Header: Tag Badge + Name
        auto hdr = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
        auto tagBadge = MakeUI<UIBadge>(std::string(tag));
        tagBadge->VAlign = UIAlignment::Center;
        hdr->AddChild(tagBadge);
        auto nameField = MakeUI<UITextInput>(sel->Name, "Layer name...");
        nameField->WidthMode = UISizeMode::Fill;
        nameField->OnChanged = [this, weakSel](const std::string& v)
        {
            if (Ref<UIElement> t = weakSel.Lock()) { t->Name = v; RebuildHierarchy(); }
        };
        hdr->AddChild(nameField);
        m_InspectorList->AddChild(hdr);

        auto makeRow = [](const std::string& label, const Ref<UIElement>& control) -> Ref<UIGrid>
        {
            auto row = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(60.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 6.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(label, 12.0f);
            lbl->InlineStyle.TextToken = "$TextMuted";
            lbl->VAlign = UIAlignment::Center;
            row->AddChild(lbl);
            row->AddChild(control);
            return row;
        };

        auto makeDrag = [](float value, float speed, float minV, float maxV, const char* fmt, std::function<void(float)> fn) -> Ref<UIDragScalar>
        {
            auto ds = MakeUI<UIDragScalar>(value, speed, std::move(fn));
            ds->Min = minV;
            ds->Max = maxV;
            ds->Format = fmt;
            return ds;
        };

        // --- 1. CONTENT ---
        auto contentSec = MakeUI<UICollapsingHeader>("CONTENT", true);
        bool hasContent = false;
        if (auto* l = dynamic_cast<UILabel*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(l->Text, "Text"); ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UILabel*>(t.get())->Text = v; };
            contentSec->AddContent(makeRow("Text", ti));
            contentSec->AddContent(makeRow("Size", makeDrag(l->FontSizeOverride, 0.5f, 0.0f, 96.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UILabel*>(t.get())->FontSizeOverride = v; })));
        }
        else if (auto* b = dynamic_cast<UIButton*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(b->GetText(), "Label"); ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UIButton*>(t.get())->SetText(v); };
            contentSec->AddContent(makeRow("Text", ti));
        }
        else if (auto* tiW = dynamic_cast<UITextInput*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(tiW->Text, "Value"); ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UITextInput*>(t.get())->Text = v; };
            contentSec->AddContent(makeRow("Text", ti));
            auto ph = MakeUI<UITextInput>(tiW->Placeholder, "Placeholder"); ph->WidthMode = UISizeMode::Fill;
            ph->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UITextInput*>(t.get())->Placeholder = v; };
            contentSec->AddContent(makeRow("Hint", ph));
        }
        else if (auto* sl = dynamic_cast<UISlider*>(sel.get()))
        {
            hasContent = true;
            contentSec->AddContent(makeRow("Value", makeDrag(sl->Value, 0.01f, sl->Min, sl->Max, "{:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UISlider*>(t.get())->Value = v; })));
        }
        else if (auto* pb = dynamic_cast<UIProgressBar*>(sel.get()))
        {
            hasContent = true;
            contentSec->AddContent(makeRow("Progress", makeDrag(pb->GetFraction(), 0.01f, 0.0f, 1.0f, "{:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UIProgressBar*>(t.get())->SetFraction(v); })));
        }
        else if (auto* sw = dynamic_cast<UIToggleSwitch*>(sel.get()))
        {
            hasContent = true;
            contentSec->AddContent(makeRow("Checked", MakeUI<UIToggleSwitch>("", sw->IsChecked(),
                [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UIToggleSwitch*>(t.get())->SetChecked(v); })));
        }
        else if (auto* cb = dynamic_cast<UICheckBox*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(cb->Label, "Label"); ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UICheckBox*>(t.get())->Label = v; };
            contentSec->AddContent(makeRow("Label", ti));
            contentSec->AddContent(makeRow("Checked", MakeUI<UIToggleSwitch>("", cb->Checked,
                [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UICheckBox*>(t.get())->Checked = v; })));
        }
        else if (auto* stack = dynamic_cast<UIStackBox*>(sel.get()))
        {
            hasContent = true;
            contentSec->AddContent(makeRow("Spacing", makeDrag(stack->Spacing, 0.5f, 0.0f, 64.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UIStackBox*>(t.get())->Spacing = v; })));
        }
        else if (auto* grid = dynamic_cast<UIGrid*>(sel.get()))
        {
            hasContent = true;
            std::string colsStr; reg.GetProperty(*grid, "Columns", colsStr);
            auto ci = MakeUI<UITextInput>(colsStr, "Auto, *"); ci->WidthMode = UISizeMode::Fill;
            ci->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) UIRegistry::Get().SetProperty(*t, "Columns", v); };
            contentSec->AddContent(makeRow("Columns", ci));
            contentSec->AddContent(makeRow("Gap", makeDrag(grid->ColumnSpacing, 0.5f, 0.0f, 48.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) { auto* g = static_cast<UIGrid*>(t.get()); g->ColumnSpacing = v; g->RowSpacing = v; } })));
        }
        if (hasContent) m_InspectorList->AddChild(contentSec);

        // --- 2. LAYOUT ---
        auto layoutSec = MakeUI<UICollapsingHeader>("LAYOUT", true);

        // Size W / H
        auto wRow = MakeUI<UIGrid>(
            std::vector<UIGridLength>{ UIGridLength::Px(72.0f), UIGridLength::Star(1.0f) },
            std::vector<UIGridLength>{}, 4.0f, 0.0f);
        wRow->AutoFlow = true;
        wRow->WidthMode = UISizeMode::Fill;
        auto wMode = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Auto", "Px", "Fill" }, static_cast<int>(sel->WidthMode),
            [weakSel](int idx) { if (auto t = weakSel.Lock()) t->WidthMode = static_cast<UISizeMode>(idx); });
        wMode->MinSize = { 0.0f, 24.0f };
        wMode->WidthMode = UISizeMode::Fill;
        const float initW = sel->FixedSize.x > 0.0f ? sel->FixedSize.x : (sel->GetBounds().Width() > 0.0f ? sel->GetBounds().Width() : m_ArtboardSize.x);
        auto wVal = makeDrag(initW, 1.0f, 0.0f, 2000.0f, "{:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->WidthMode = UISizeMode::Fixed; t->FixedSize.x = v; } });
        wVal->WidthMode = UISizeMode::Fill;
        wRow->AddChild(wMode); wRow->AddChild(wVal);
        layoutSec->AddContent(makeRow("Width", wRow));

        auto hRow = MakeUI<UIGrid>(
            std::vector<UIGridLength>{ UIGridLength::Px(72.0f), UIGridLength::Star(1.0f) },
            std::vector<UIGridLength>{}, 4.0f, 0.0f);
        hRow->AutoFlow = true;
        hRow->WidthMode = UISizeMode::Fill;
        auto hMode = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Auto", "Px", "Fill" }, static_cast<int>(sel->HeightMode),
            [weakSel](int idx) { if (auto t = weakSel.Lock()) t->HeightMode = static_cast<UISizeMode>(idx); });
        hMode->MinSize = { 0.0f, 24.0f };
        hMode->WidthMode = UISizeMode::Fill;
        const float initH = sel->FixedSize.y > 0.0f ? sel->FixedSize.y : (sel->GetBounds().Height() > 0.0f ? sel->GetBounds().Height() : m_ArtboardSize.y);
        auto hVal = makeDrag(initH, 1.0f, 0.0f, 2000.0f, "{:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->HeightMode = UISizeMode::Fixed; t->FixedSize.y = v; } });
        hVal->WidthMode = UISizeMode::Fill;
        hRow->AddChild(hMode); hRow->AddChild(hVal);
        layoutSec->AddContent(makeRow("Height", hRow));

        // Visual 4-Icon Alignment Bars (Figma / Noesis style!)
        auto hAlignBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
        const std::pair<EditorIcon, UIAlignment> hAligns[4] = {
            { EditorIcon::AlignLeft, UIAlignment::Start },
            { EditorIcon::AlignCenterH, UIAlignment::Center },
            { EditorIcon::AlignRight, UIAlignment::End },
            { EditorIcon::AlignStretchH, UIAlignment::Stretch }
        };
        for (const auto& [ic, al] : hAligns)
        {
            hAlignBar->AddChild(MakeUI<StudioIconButton>(ic, "Horizontal Alignment", [this, weakSel, al]()
            {
                if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->HAlign = al; RebuildInspector(); }
            }, sel->HAlign == al));
        }
        layoutSec->AddContent(makeRow("H Align", hAlignBar));

        auto vAlignBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
        const std::pair<EditorIcon, UIAlignment> vAligns[4] = {
            { EditorIcon::AlignTop, UIAlignment::Start },
            { EditorIcon::AlignCenterV, UIAlignment::Center },
            { EditorIcon::AlignBottom, UIAlignment::End },
            { EditorIcon::AlignStretchV, UIAlignment::Stretch }
        };
        for (const auto& [ic, al] : vAligns)
        {
            vAlignBar->AddChild(MakeUI<StudioIconButton>(ic, "Vertical Alignment", [this, weakSel, al]()
            {
                if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->VAlign = al; RebuildInspector(); }
            }, sel->VAlign == al));
        }
        layoutSec->AddContent(makeRow("V Align", vAlignBar));

        // Padding & Margin (H / V compact pairs)
        auto padRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        padRow->WidthMode = UISizeMode::Fill;
        auto padH = makeDrag(sel->Padding.Left, 0.5f, 0.0f, 64.0f, "H {:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->Padding.Left = v; t->Padding.Right = v; } });
        padH->WidthMode = UISizeMode::Fill;
        auto padV = makeDrag(sel->Padding.Top, 0.5f, 0.0f, 64.0f, "V {:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->Padding.Top = v; t->Padding.Bottom = v; } });
        padV->WidthMode = UISizeMode::Fill;
        padRow->AddChild(padH); padRow->AddChild(padV);
        layoutSec->AddContent(makeRow("Padding", padRow));

        auto marRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        marRow->WidthMode = UISizeMode::Fill;
        auto marH = makeDrag(sel->Margin.Left, 0.5f, 0.0f, 64.0f, "H {:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->Margin.Left = v; t->Margin.Right = v; } });
        marH->WidthMode = UISizeMode::Fill;
        auto marV = makeDrag(sel->Margin.Top, 0.5f, 0.0f, 64.0f, "V {:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->Margin.Top = v; t->Margin.Bottom = v; } });
        marV->WidthMode = UISizeMode::Fill;
        marRow->AddChild(marH); marRow->AddChild(marV);
        layoutSec->AddContent(makeRow("Margin", marRow));

        // Contextual parent properties
        if (sel->GetParent() && dynamic_cast<UIDockPanel*>(sel->GetParent()) != nullptr)
        {
            auto dockDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Left", "Top", "Right", "Bottom", "Fill" }, static_cast<int>(sel->Dock),
                [weakSel](int idx) { if (auto t = weakSel.Lock()) t->Dock = static_cast<UIDock>(idx); });
            layoutSec->AddContent(makeRow("Dock", dockDrop));
        }
        if (sel->GetParent() && dynamic_cast<UICanvas*>(sel->GetParent()) != nullptr)
        {
            auto anchorGrid = MakeUI<AnchorGridWidget>([this, weakSel](UIAnchorPreset p)
            {
                if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->SetAnchorPreset(p, t->AnchorOffsets); }
            });
            layoutSec->AddContent(makeRow("Anchor", anchorGrid));
        }

        m_InspectorList->AddChild(layoutSec);

        // --- 3. APPEARANCE ---
        auto appSec = MakeUI<UICollapsingHeader>("APPEARANCE", true);

        appSec->AddContent(makeRow("Fill", MakeUI<UIToggleSwitch>("", sel->DrawBackground,
            [weakSel](bool v) { if (auto t = weakSel.Lock()) t->DrawBackground = v; })));

        const UIColor initFill = sel->InlineStyle.FillColor.value_or(UIColor{ 0.106f, 0.122f, 0.165f, 1.0f });
        appSec->AddContent(makeRow("Color", MakeUI<UIColorEdit>(ctx, initFill, [weakSel](const UIColor& c)
        {
            if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.FillToken.clear(); t->InlineStyle.FillColor = c; }
        })));

        // Theme Token Quick-Swatches
        auto tokRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        for (const char* tok : { "Surface0", "Surface1", "Surface2", "Accent", "Success", "Warning", "Danger" })
        {
            auto sw = MakeUI<UIButton>("", [weakSel, name = std::string("$") + tok]()
            {
                if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.FillColor.reset(); t->InlineStyle.FillToken = name; }
            });
            sw->WidthMode = UISizeMode::Fixed; sw->HeightMode = UISizeMode::Fixed;
            sw->FixedSize = { 20.0f, 20.0f };
            sw->InlineStyle.FillToken = std::string("$") + tok;
            sw->InlineStyle.CornerRadius = UICornerRadius::All(4.0f);
            sw->Tooltip = std::string("$") + tok;
            tokRow->AddChild(sw);
        }
        appSec->AddContent(makeRow("Tokens", tokRow));

        const float initRad = sel->InlineStyle.CornerRadius ? sel->InlineStyle.CornerRadius->TopLeft : 4.0f;
        appSec->AddContent(makeRow("Radius", makeDrag(initRad, 0.5f, 0.0f, 64.0f, "{:.0f} px",
            [weakSel](float v) { if (auto t = weakSel.Lock()) t->InlineStyle.CornerRadius = UICornerRadius::All(v); })));

        appSec->AddContent(makeRow("Opacity", MakeUI<UISlider>(sel->Opacity, 0.0f, 1.0f,
            [weakSel](float v) { if (auto t = weakSel.Lock()) t->Opacity = v; })));

        auto chips = MakeUI<UIWrapBox>(4.0f, 4.0f);
        for (const char* cls : { "primary", "danger", "success", "warning", "compact", "pill", "elevated" })
        {
            const bool active = std::find(sel->StyleClasses.begin(), sel->StyleClasses.end(), cls) != sel->StyleClasses.end() ||
                                sel->StyleVariant == cls;
            auto chip = MakeUI<UIButton>(cls, [this, weakSel, name = std::string(cls)]()
            {
                if (auto t = weakSel.Lock())
                {
                    PushUndoSnapshot();
                    if (name == "primary") t->StyleVariant = (t->StyleVariant == "primary") ? "" : "primary";
                    else
                    {
                        auto it = std::find(t->StyleClasses.begin(), t->StyleClasses.end(), name);
                        if (it != t->StyleClasses.end()) t->StyleClasses.erase(it);
                        else t->StyleClasses.push_back(name);
                    }
                    RebuildInspector();
                }
            });
            chip->StyleClasses.push_back("compact");
            if (active) chip->StyleVariant = "primary";
            chips->AddChild(chip);
        }
        appSec->AddContent(makeRow("Classes", chips));

        m_InspectorList->AddChild(appSec);
    }

    void UIEditorWorkspace::RebuildThemePanel()
    {
        if (!m_ThemeList) return;
        m_ThemeList->ClearChildren();

        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        Ref<UITheme> theme = ctx ? ctx->GetTheme() : nullptr;
        if (!theme)
        {
            m_ThemeList->AddChild(MakeUI<UILabel>("No active theme.", 12.5f));
            return;
        }

        auto hdr = MakeUI<UILabel>("LIVE THEME TOKENS", 11.0f);
        hdr->InlineStyle.TextToken = "$TextMuted";
        m_ThemeList->AddChild(hdr);

        for (const char* tok : { "Background", "Surface0", "Surface1", "Surface2", "Border", "Accent", "Success", "Warning", "Danger", "Text", "TextMuted" })
        {
            auto row = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(90.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 6.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(tok, 12.0f);
            lbl->VAlign = UIAlignment::Center;
            lbl->InlineStyle.TextToken = "$TextMuted";
            row->AddChild(lbl);

            const UIColor col = theme->GetToken(tok);
            row->AddChild(MakeUI<UIColorEdit>(ctx, col, [ctx, name = std::string(tok)](const UIColor& c)
            {
                if (ctx && ctx->GetTheme())
                    ctx->GetTheme()->SetToken(name, c);
            }));
            m_ThemeList->AddChild(row);
        }
    }

    void UIEditorWorkspace::AddWidgetToSelected(std::string_view tagName)
    {
        Ref<UIElement> created = UIRegistry::Get().Create(tagName);
        if (!created) return;
        PushUndoSnapshot();

        if (auto* lbl = dynamic_cast<UILabel*>(created.get())) lbl->Text = "Label";
        else if (auto* btn = dynamic_cast<UIButton*>(created.get())) btn->SetText("Button");
        else if (auto* cb = dynamic_cast<UICheckBox*>(created.get())) cb->Label = "CheckBox";
        else if (auto* badge = dynamic_cast<UIBadge*>(created.get())) badge->SetText("Badge");
        else if (auto* grid = dynamic_cast<UIGrid*>(created.get()))
        {
            grid->ColumnDefs = { UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) };
            grid->AutoFlow = true;
        }

        Ref<UIElement> target = m_Selected.Lock();
        if (target && !IsContainerTag(UIRegistry::Get().GetTagName(*target)) && target->GetParent())
            target = Ref<UIElement>(target->GetParent());
        if (!target) target = m_DocRoot;
        if (!target) return;

        target->AddChild(created);
        SelectElement(created.get());
        SetStatus("Inserted <" + std::string(tagName) + ">");
    }

    void UIEditorWorkspace::DuplicateSelected()
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || sel == m_DocRoot || !sel->GetParent()) return;
        PushUndoSnapshot();
        const std::string xml = UIMarkup::SaveXmlString(*sel);
        if (Ref<UIElement> clone = UIMarkup::LoadXmlString(xml))
        {
            if (dynamic_cast<UICanvas*>(sel->GetParent()))
            {
                clone->AnchorOffsets.Left += 16.0f;
                clone->AnchorOffsets.Top += 16.0f;
            }
            sel->GetParent()->AddChild(clone);
            SelectElement(clone.get());
            SetStatus("Duplicated layer.");
        }
    }

    void UIEditorWorkspace::DeleteSelected()
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || sel == m_DocRoot || !sel->GetParent())
        {
            SetStatus("Cannot delete document root.");
            return;
        }
        PushUndoSnapshot();
        UIElement* parent = sel->GetParent();
        parent->RemoveChild(sel);
        SelectElement(parent);
        SetStatus("Deleted layer.");
    }

    void UIEditorWorkspace::MoveSelected(int delta)
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || !sel->GetParent()) return;
        UIElement* parent = sel->GetParent();
        const auto& kids = parent->GetChildren();
        int idx = -1;
        for (int i = 0; i < static_cast<int>(kids.size()); ++i)
            if (kids[i] == sel) { idx = i; break; }
        const int targetIdx = idx + delta;
        if (idx < 0 || targetIdx < 0 || targetIdx >= static_cast<int>(kids.size())) return;

        PushUndoSnapshot();
        std::vector<Ref<UIElement>> reordered = kids;
        std::swap(reordered[idx], reordered[targetIdx]);
        parent->ClearChildren();
        for (const auto& c : reordered) parent->AddChild(c);
        RebuildHierarchy();
    }

    void UIEditorWorkspace::SetStatus(std::string msg)
    {
        if (m_StatusLabel) m_StatusLabel->Text = std::move(msg);
    }

    void UIEditorWorkspace::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(m_ViewMode, m_LightTheme, m_LeftTab, m_RightTab, m_ArtboardSize, m_StagePan, m_StageZoom,
          m_CurrentPath.string(), static_cast<const void*>(m_Selected.Lock().get()));
    }
}

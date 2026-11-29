#include "NoxUIEditor/UIEditorWorkspace.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <optional>
#include <sstream>

#include "NoxUIEditor/EditorIcons.h"
#include "NoxUIEditor/StudioTheme.h"

namespace NoxUI::Editor
{
    namespace
    {
        bool IsContainerTag(std::string_view tag)
        {
            return tag == "VStack" || tag == "HStack" || tag == "Grid" || tag == "DockPanel" ||
                   tag == "Canvas" || tag == "Overlay" || tag == "ScrollView" || tag == "WrapBox" ||
                   tag == "Panel"  || tag == "Box";
        }

        std::string ToLowerStr(std::string_view sv)
        {
            std::string out;
            out.reserve(sv.size());
            for (char c : sv)
                out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            return out;
        }

        // Small crisp icon-only header widget for Properties top bar.
        class InlineTagIcon final : public UIElement
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(InlineTagIcon); }
            EditorIcon Icon;
            explicit InlineTagIcon(EditorIcon ic) : Icon(ic)
            {
                WidthMode = UISizeMode::Fixed;
                HeightMode = UISizeMode::Fixed;
                FixedSize = { 20.0f, 20.0f };
                DrawBackground = false;
                HitTestMode = UIHitTestMode::None;
            }
            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                DrawEditorIcon(dl, Icon, GetBounds().Center(), 16.0f, theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f }));
            }
            void HashState(UIStateHasher& h) const override { UIElement::HashState(h); h(static_cast<uint8_t>(Icon)); }
        };

        // Subtle Figma / Noesis-style dot-grid backdrop behind the artboard.
        class StageDotGridBackdrop final : public UIElement
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(StageDotGridBackdrop); }
            StageDotGridBackdrop()
            {
                WidthMode = UISizeMode::Fill;
                HeightMode = UISizeMode::Fill;
                DrawBackground = false;
                HitTestMode = UIHitTestMode::None;
            }

            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                const UIColor bg = theme.GetToken("Background", { 0.094f, 0.094f, 0.102f, 1.0f });
                IconRect(dl, b.Min, b.Max, bg);

                const bool isLight = (bg.r + bg.g + bg.b) > 1.5f;
                const UIColor dotCol = isLight
                    ? UIColor{ 0.0f, 0.0f, 0.0f, 0.10f }
                    : UIColor{ 1.0f, 1.0f, 1.0f, 0.065f };

                constexpr float step = 24.0f;
                const float startX = std::floor(b.Min.x / step) * step + step * 0.5f;
                const float startY = std::floor(b.Min.y / step) * step + step * 0.5f;
                for (float y = startY; y < b.Max.y; y += step)
                {
                    for (float x = startX; x < b.Max.x; x += step)
                        IconRect(dl, { x, y }, { x + 1.5f, y + 1.5f }, dotCol);
                }
            }
        };

        // Visual 3x3 Anchor Preset grid for Canvas children.
        class AnchorGridWidget final : public UIElement
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(AnchorGridWidget); }
            std::function<void(UIAnchorPreset)> OnPreset;

            explicit AnchorGridWidget(std::function<void(UIAnchorPreset)> onPreset)
                : OnPreset(std::move(onPreset))
            {
                WidthMode = UISizeMode::Fixed;
                HeightMode = UISizeMode::Fixed;
                FixedSize = { 84.0f, 84.0f };
                DrawBackground = false;
                Focusable = true;
            }

            bool OnPointerMove(const UIPointerEvent& e) override
            {
                m_HoverCell = CellAt(e.Position);
                return false;
            }

            bool OnPointerLeave(const UIPointerEvent&) override
            {
                m_HoverCell = -1;
                return false;
            }

            bool OnPointerDown(const UIPointerEvent& e) override
            {
                if (e.Button != UIMouseButton::Left) return false;
                const int c = CellAt(e.Position);
                if (c >= 0 && c < 9 && OnPreset)
                {
                    static constexpr UIAnchorPreset kPresets[9] = {
                        UIAnchorPreset::TopLeft,    UIAnchorPreset::TopCenter,    UIAnchorPreset::TopRight,
                        UIAnchorPreset::CenterLeft, UIAnchorPreset::Center,       UIAnchorPreset::CenterRight,
                        UIAnchorPreset::BottomLeft, UIAnchorPreset::BottomCenter, UIAnchorPreset::BottomRight
                    };
                    m_SelectedCell = c;
                    OnPreset(kPresets[c]);
                    return true;
                }
                return false;
            }

            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                const UIColor inputBg = theme.GetToken("InputBg", { 0.078f, 0.078f, 0.086f, 1.0f });
                const UIColor border = theme.GetToken("Border", { 0.220f, 0.220f, 0.239f, 1.0f });
                const UIColor accent = theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f });
                const UIColor muted  = theme.GetToken("TextMuted", { 0.650f, 0.650f, 0.690f, 1.0f });

                dl.AddRoundedRect(b.Min, b.Max, inputBg, glm::vec4(4.0f), 1.0f, border);
                const float cell = (b.Width() - 12.0f) / 3.0f;
                for (int r = 0; r < 3; ++r)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        const int idx = r * 3 + c;
                        const UIVec2 p0{ b.Min.x + 6.0f + c * cell + 2.0f, b.Min.y + 6.0f + r * cell + 2.0f };
                        const UIVec2 p1{ p0.x + cell - 4.0f, p0.y + cell - 4.0f };
                        const bool active = (idx == m_SelectedCell);
                        const bool hover  = (idx == m_HoverCell);
                        dl.AddRoundedRect(p0, p1,
                            active ? accent : (hover ? UIColor{ accent.r, accent.g, accent.b, 0.35f } : UIColor{ 1, 1, 1, 0.06f }),
                            glm::vec4(3.0f));
                        const UIVec2 cc = (p0 + p1) * 0.5f;
                        IconRect(dl, { cc.x - 2.0f, cc.y - 2.0f }, { cc.x + 2.0f, cc.y + 2.0f },
                            active ? UIColor{ 1, 1, 1, 1 } : muted);
                    }
                }
            }

            void HashState(UIStateHasher& h) const override
            {
                UIElement::HashState(h);
                h(m_HoverCell, m_SelectedCell);
            }

        private:
            int CellAt(const UIVec2& p) const
            {
                const UIRect& b = GetBounds();
                if (!b.Contains(p)) return -1;
                const int c = std::clamp(static_cast<int>((p.x - b.Min.x) / (b.Width() / 3.0f)), 0, 2);
                const int r = std::clamp(static_cast<int>((p.y - b.Min.y) / (b.Height() / 3.0f)), 0, 2);
                return r * 3 + c;
            }
            int m_HoverCell = -1;
            int m_SelectedCell = 4;
        };

        // Interactive canvas overlay: zoom-accurate picking, 8 resize handles, drag-move with smart center snap,
        // hover highlight, and clamped Noesis-style selection pill.
        class EditorStageOverlay final : public UIElement
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(EditorStageOverlay); }
            enum class Handle : int8_t { None = -1, NW = 0, N, NE, E, SE, S, SW, W, Move, Pan };

            EditorStageOverlay(
                UIElement* docRoot,
                UIElement* artboardFrame,
                WeakRef<UIElement>* selectedPtr,
                UIVec2* panPtr,
                float* zoomPtr,
                std::function<void(UIElement*)> onSelect,
                std::function<void()> onBeforeMutate,
                std::function<void()> onAfterMutate,
                std::function<void()> onZoomChanged)
                : m_DocRoot(docRoot)
                , m_ArtboardFrame(artboardFrame)
                , m_SelectedPtr(selectedPtr)
                , m_PanPtr(panPtr)
                , m_ZoomPtr(zoomPtr)
                , m_OnSelect(std::move(onSelect))
                , m_OnBeforeMutate(std::move(onBeforeMutate))
                , m_OnAfterMutate(std::move(onAfterMutate))
                , m_OnZoomChanged(std::move(onZoomChanged))
            {
                HitTestMode = UIHitTestMode::Self;
                DrawBackground = false;
                WidthMode = UISizeMode::Fill;
                HeightMode = UISizeMode::Fill;
            }

            void SetDocRoot(UIElement* docRoot) { m_DocRoot = docRoot; }

            UIVec2 ScreenToLayout(const UIVec2& screenPt) const
            {
                if (!m_ArtboardFrame) return screenPt;
                const UIVec2 pivot = m_ArtboardFrame->GetBounds().Center();
                const UIVec2 pan = m_PanPtr ? *m_PanPtr : UIVec2(0.0f);
                const float zoom = (m_ZoomPtr && *m_ZoomPtr > 0.1f) ? *m_ZoomPtr : 1.0f;
                return pivot + (screenPt - pan - pivot) / zoom;
            }

            UIRect LayoutToScreen(const UIRect& r) const
            {
                if (!m_ArtboardFrame) return r;
                const UIVec2 pivot = m_ArtboardFrame->GetBounds().Center();
                const UIVec2 pan = m_PanPtr ? *m_PanPtr : UIVec2(0.0f);
                const float zoom = (m_ZoomPtr && *m_ZoomPtr > 0.1f) ? *m_ZoomPtr : 1.0f;
                return { pivot + (r.Min - pivot) * zoom + pan, pivot + (r.Max - pivot) * zoom + pan };
            }

            static UIElement* FindDeepestEditableAt(UIElement* node, const UIVec2& layoutPos)
            {
                if (!node || !node->IsPaintVisible()) return nullptr;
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
                if (e.Button != UIMouseButton::Left) return false;

                if (UIContext* ctx = UIContext::GetCurrent())
                    ctx->CancelPendingDrag();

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

                if (!m_DocRoot) return false;
                UIElement* hit = FindDeepestEditableAt(m_DocRoot, ScreenToLayout(e.Position));
                if (!hit) hit = m_DocRoot;
                if (m_OnSelect) m_OnSelect(hit);

                if (hit && hit != m_DocRoot && hit->GetParent() && dynamic_cast<UICanvas*>(hit->GetParent()) != nullptr)
                {
                    if (m_OnBeforeMutate) m_OnBeforeMutate();
                    m_ActiveHandle = Handle::Move;
                    m_DragStartMouse = e.Position;
                    m_DragStartSize = hit->GetBounds().Size();
                    m_DragStartOffsets = hit->AnchorOffsets;
                }
                return true;
            }

            bool OnPointerUp(const UIPointerEvent&) override
            {
                if (m_ActiveHandle != Handle::None)
                {
                    const bool mutated = (m_ActiveHandle != Handle::Pan);
                    m_ActiveHandle = Handle::None;
                    m_SnapX = -1.0f;
                    m_SnapY = -1.0f;
                    if (mutated && m_OnAfterMutate) m_OnAfterMutate();
                    return true;
                }
                return false;
            }

            bool OnMouseWheel(const UIPointerEvent& e) override
            {
                if (!m_ZoomPtr) return false;
                const float factor = e.ScrollDelta.y > 0.0f ? 1.1f : 0.90909f;
                *m_ZoomPtr = std::clamp(*m_ZoomPtr * factor, 0.25f, 3.0f);
                ApplyStageTransform();
                if (m_OnZoomChanged) m_OnZoomChanged();
                return true;
            }

            void ApplyStageTransform()
            {
                if (!m_ArtboardFrame) return;
                const UIVec2 pan = m_PanPtr ? *m_PanPtr : UIVec2(0.0f);
                const float zoom = m_ZoomPtr ? *m_ZoomPtr : 1.0f;
                m_ArtboardFrame->RenderTransform.Translate = pan;
                m_ArtboardFrame->RenderTransform.Scale = { zoom, zoom };
            }

            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                const UIRect& stageB = GetBounds();
                const UIColor accent = theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f });

                if (m_SnapX >= 0.0f)
                {
                    const UIVec2 p = LayoutToScreen({ { m_SnapX, 0 }, { m_SnapX, 0 } }).Min;
                    IconLine(dl, { p.x, stageB.Min.y }, { p.x, stageB.Max.y }, { 0.95f, 0.25f, 0.65f, 0.85f }, 1.0f);
                }
                if (m_SnapY >= 0.0f)
                {
                    const UIVec2 p = LayoutToScreen({ { 0, m_SnapY }, { 0, m_SnapY } }).Min;
                    IconLine(dl, { stageB.Min.x, p.y }, { stageB.Max.x, p.y }, { 0.95f, 0.25f, 0.65f, 0.85f }, 1.0f);
                }

                Ref<UIElement> sel = m_SelectedPtr ? m_SelectedPtr->Lock() : nullptr;
                if (Ref<UIElement> hov = m_Hovered.Lock(); hov && hov != sel)
                {
                    const UIRect hb = LayoutToScreen(hov->GetBounds());
                    IconRect(dl, hb.Min, hb.Max, { 0, 0, 0, 0 }, 1.0f, { accent.r, accent.g, accent.b, 0.55f });
                }

                if (!sel) return;
                const UIRect sb = LayoutToScreen(sel->GetBounds());
                IconRect(dl, sb.Min, sb.Max, { 0, 0, 0, 0 }, 1.5f, accent);

                if (sel.get() != m_DocRoot)
                {
                    for (const UIVec2& pt : GetHandlePositions(sb))
                    {
                        IconRect(dl, { pt.x - 3.5f, pt.y - 3.5f }, { pt.x + 3.5f, pt.y + 3.5f },
                            { 1.0f, 1.0f, 1.0f, 1.0f }, 1.25f, accent);
                    }
                }

                // Clean selection pill clamped inside stage
                const std::string_view tag = UIRegistry::Get().GetTagName(*sel);
                std::string pill = std::string(tag);
                if (!sel->Name.empty()) pill += "  #" + sel->Name;
                pill += "  " + std::to_string(static_cast<int>(std::round(sel->GetBounds().Width()))) + "x" +
                        std::to_string(static_cast<int>(std::round(sel->GetBounds().Height())));

                constexpr float fs = 12.0f;
                const UIVec2 tsz = UILabel::MeasureText(pill, nullptr, fs);
                const float pw = tsz.x + 14.0f;
                const float ph = tsz.y + 6.0f;
                float px = std::clamp(sb.Min.x, stageB.Min.x + 6.0f, std::max(stageB.Min.x + 6.0f, stageB.Max.x - pw - 6.0f));
                float py = sb.Min.y - ph - 5.0f;
                if (py < stageB.Min.y + 4.0f) py = sb.Min.y + 5.0f;

                dl.AddRoundedRect({ px, py }, { px + pw, py + ph }, accent, glm::vec4(3.0f));
                dl.AddText(pill, nullptr, { px + 7.0f, py + 3.0f }, fs, { 1.0f, 1.0f, 1.0f, 1.0f });
            }

            void HashState(UIStateHasher& h) const override
            {
                UIElement::HashState(h);
                h(static_cast<int8_t>(m_ActiveHandle), m_SnapX, m_SnapY);
                if (Ref<UIElement> s = m_SelectedPtr ? m_SelectedPtr->Lock() : nullptr)
                    h(s->GetId(), s->GetBounds().Min.x, s->GetBounds().Min.y, s->GetBounds().Max.x, s->GetBounds().Max.y);
                if (Ref<UIElement> hv = m_Hovered.Lock())
                    h(hv->GetId());
            }

        private:
            static std::array<UIVec2, 8> GetHandlePositions(const UIRect& b)
            {
                const float mx = (b.Min.x + b.Max.x) * 0.5f;
                const float my = (b.Min.y + b.Max.y) * 0.5f;
                return {{
                    { b.Min.x, b.Min.y }, { mx, b.Min.y }, { b.Max.x, b.Min.y },
                    { b.Max.x, my },      { b.Max.x, b.Max.y }, { mx, b.Max.y },
                    { b.Min.x, b.Max.y }, { b.Min.x, my }
                }};
            }

            static Handle HitTestHandle(const UIRect& b, const UIVec2& p)
            {
                const auto pts = GetHandlePositions(b);
                for (size_t i = 0; i < pts.size(); ++i)
                {
                    if (std::abs(p.x - pts[i].x) <= 6.5f && std::abs(p.y - pts[i].y) <= 6.5f)
                        return static_cast<Handle>(i);
                }
                return Handle::None;
            }

            UIElement* m_DocRoot = nullptr;
            UIElement* m_ArtboardFrame = nullptr;
            WeakRef<UIElement>* m_SelectedPtr = nullptr;
            UIVec2* m_PanPtr = nullptr;
            float* m_ZoomPtr = nullptr;
            WeakRef<UIElement> m_Hovered;
            std::function<void(UIElement*)> m_OnSelect;
            std::function<void()> m_OnBeforeMutate;
            std::function<void()> m_OnAfterMutate;
            std::function<void()> m_OnZoomChanged;

            Handle m_ActiveHandle = Handle::None;
            UIVec2 m_DragStartMouse{ 0.0f };
            UIVec2 m_DragStartSize{ 0.0f };
            UIVec2 m_DragStartPan{ 0.0f };
            UIThickness m_DragStartOffsets{};
            float m_SnapX = -1.0f;
            float m_SnapY = -1.0f;
        };

        constexpr const char* kTemplates[] = {
            // 0: Game Settings
            R"(
<DockPanel Name="SettingsScreen" Padding="20" Spacing="12">
    <HStack Name="Header" Dock="Top" Padding="12, 8" Spacing="8" Bg="$Surface1" Radius="6">
        <Label Name="Title" Text="Game Settings" FontSize="18" />
        <Spacer />
        <Badge Text="v1.0" />
        <Button Name="ApplyBtn" Text="Apply" Classes="primary compact" />
    </HStack>
    <Grid Name="ControlsGrid" Columns="Auto, *" Gap="12" AutoFlow="true" Padding="16" Bg="$Surface1" Radius="6">
        <Label Text="Master Volume" VAlign="Center" />
        <Slider Name="VolumeSlider" Value="0.75" />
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
    <VStack Name="VitalCard" Anchor="TopLeft" Margin="18" Width="250" Padding="12" Spacing="8" Bg="$Surface1" Radius="8">
        <HStack Spacing="8">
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
        // 1. Sleek 36px Left Activity Rail (like Noesis Studio / VS Code)
        // =====================================================================
        auto rail = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
        rail->Dock = UIDock::Left;
        rail->WidthMode = UISizeMode::Fixed;
        rail->FixedSize = { 38.0f, 0.0f };
        rail->StyleClass = "Panel";
        rail->DrawBackground = true;
        rail->Padding = UIThickness::Symmetric(4.0f, 8.0f);

        auto addRailBtn = [&](EditorIcon ic, const char* tip, std::function<void()> fn) -> Ref<StudioIconButton>
        {
            auto b = MakeUI<StudioIconButton>(ic, tip, std::move(fn), false, 30.0f);
            b->HAlign = UIAlignment::Center;
            rail->AddChild(b);
            return b;
        };

        addRailBtn(EditorIcon::Plus, "Open / Focus Add Element Panel", [this]()
        {
            if (m_DockSpace && !m_DockSpace->HasPanel("Add Element"))
                m_DockSpace->AddPanel("Add Element", m_AddElementPanel, UIDockDropZone::OuterLeft, "", 0.21f);
        });
        addRailBtn(EditorIcon::Layers, "Open / Focus Navigator Panel", [this]()
        {
            if (m_DockSpace && !m_DockSpace->HasPanel("Navigator"))
                m_DockSpace->AddPanel("Navigator", m_NavigatorPanel, UIDockDropZone::Bottom, "Add Element", 0.50f);
        });
        addRailBtn(EditorIcon::Code, "Open / Focus XML Code Panel", [this]()
        {
            RefreshCodeView();
            if (m_DockSpace && !m_DockSpace->HasPanel("XML Code"))
                m_DockSpace->AddPanel("XML Code", m_CodePanel, UIDockDropZone::Center, "Viewport", 1.0f);
        });
        addRailBtn(EditorIcon::Palette, "Open / Focus Theme Panel", [this]()
        {
            if (m_DockSpace && !m_DockSpace->HasPanel("Theme"))
                m_DockSpace->AddPanel("Theme", m_ThemePanel, UIDockDropZone::Center, "Properties", 1.0f);
        });

        rail->AddChild(MakeUI<UISpacer>(1.0f));

        addRailBtn(EditorIcon::Save, "Save .nui XML (Ctrl+S)", [this]()
        {
            SaveDocument(m_PathInput ? m_PathInput->Text : m_CurrentPath.string());
        });
        addRailBtn(EditorIcon::Cook, "Cook .nuib Binary", [this]()
        {
            std::filesystem::path p(m_PathInput ? m_PathInput->Text : m_CurrentPath.string());
            p.replace_extension(".nuib");
            CookDocument(p);
        });
        m_ThemeBtn = addRailBtn(EditorIcon::Sun, "Toggle Dark / Light Theme", [this]() { SetLightTheme(!m_LightTheme); });

        rootDock->AddChild(rail);

        // =====================================================================
        // 2. Compact 24px Status Bar
        // =====================================================================
        auto statusBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        statusBar->Dock = UIDock::Bottom;
        statusBar->HeightMode = UISizeMode::Fixed;
        statusBar->FixedSize = { 0.0f, 24.0f };
        statusBar->StyleClass = "TopBar";
        statusBar->DrawBackground = true;
        statusBar->Padding = UIThickness::Symmetric(10.0f, 3.0f);

        m_BreadcrumbLabel = MakeUI<UILabel>("SettingsScreen", 12.0f);
        m_BreadcrumbLabel->VAlign = UIAlignment::Center;
        statusBar->AddChild(m_BreadcrumbLabel);
        statusBar->AddChild(MakeUI<UISpacer>(1.0f));

        m_StatusLabel = MakeUI<UILabel>("Drag panel tabs to dock or float  |  Right-drag: Pan  |  Scroll: Zoom", 12.0f);
        m_StatusLabel->VAlign = UIAlignment::Center;
        m_StatusLabel->InlineStyle.TextToken = "$TextMuted";
        statusBar->AddChild(m_StatusLabel);
        rootDock->AddChild(statusBar);

        // =====================================================================
        // 3. Real IDE UIDockSpace (all panels are movable, dockable, floatable!)
        // =====================================================================
        m_ViewportPanel   = BuildViewportPanel();
        m_CodePanel       = BuildCodePanel();
        m_AddElementPanel = BuildAddElementPanel();
        m_NavigatorPanel  = BuildNavigatorPanel();
        m_PropertiesPanel = BuildPropertiesPanel();
        m_ThemePanel      = BuildThemePanel();

        m_DockSpace = MakeUI<UIDockSpace>();
        m_DockSpace->SetContext(m_Context);
        m_DockSpace->WidthMode = UISizeMode::Fill;
        m_DockSpace->HeightMode = UISizeMode::Fill;

        // Default Noesis Studio layout:
        // Left-Top: Add Element | Left-Bottom: Navigator | Center: Viewport + XML Code | Right: Properties + Theme
        m_DockSpace->AddPanel("Viewport",    m_ViewportPanel,   UIDockDropZone::Center, "", 1.0f);
        m_DockSpace->AddPanel("XML Code",    m_CodePanel,       UIDockDropZone::Center, "Viewport", 1.0f);
        m_DockSpace->AddPanel("Add Element", m_AddElementPanel, UIDockDropZone::Left,   "Viewport", 0.22f);
        m_DockSpace->AddPanel("Navigator",   m_NavigatorPanel,  UIDockDropZone::Bottom, "Add Element", 0.52f);
        m_DockSpace->AddPanel("Properties",  m_PropertiesPanel, UIDockDropZone::Right,  "Viewport", 0.27f);
        m_DockSpace->AddPanel("Theme",       m_ThemePanel,      UIDockDropZone::Center, "Properties", 1.0f);

        // Activate primary tabs in center & right
        if (auto vpNode = m_DockSpace->FindNodeByPanelTitle("Viewport"); vpNode && vpNode->TabPanel)
            vpNode->TabPanel->SetActiveTab(0);
        if (auto prNode = m_DockSpace->FindNodeByPanelTitle("Properties"); prNode && prNode->TabPanel)
            prNode->TabPanel->SetActiveTab(0);

        rootDock->AddChild(m_DockSpace);
        AddChild(rootDock);
    }

    Ref<UIElement> UIEditorWorkspace::BuildViewportPanel()
    {
        auto root = MakeUI<UIDockPanel>(true, 0.0f);
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;

        // Clean 34px flat Viewport Toolbar (like Noesis Studio)
        auto bar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        bar->Dock = UIDock::Top;
        bar->HeightMode = UISizeMode::Fixed;
        bar->FixedSize = { 0.0f, 36.0f };
        bar->StyleClass = "TopBar";
        bar->DrawBackground = true;
        bar->Padding = UIThickness::Symmetric(8.0f, 4.0f);

        auto tplDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "Settings", "Game HUD", "Login Card", "Blank Canvas" }, 0,
            [this](int idx) { LoadTemplate(idx); });
        tplDrop->WidthMode = UISizeMode::Fixed;
        tplDrop->FixedSize = { 126.0f, 26.0f };
        tplDrop->VAlign = UIAlignment::Center;
        bar->AddChild(tplDrop);

        auto addFlatBtn = [&](EditorIcon ic, const char* tip, std::function<void()> fn)
        {
            auto b = MakeUI<StudioIconButton>(ic, tip, std::move(fn), false, 26.0f);
            b->VAlign = UIAlignment::Center;
            bar->AddChild(b);
        };
        addFlatBtn(EditorIcon::Undo, "Undo (Ctrl+Z)", [this]() { Undo(); });
        addFlatBtn(EditorIcon::Redo, "Redo (Ctrl+Y)", [this]() { Redo(); });
        addFlatBtn(EditorIcon::Duplicate, "Duplicate (Ctrl+D)", [this]() { DuplicateSelected(); });
        addFlatBtn(EditorIcon::Trash, "Delete (Del)", [this]() { DeleteSelected(); });

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        // Centered Play / Design toggle button
        m_PlayBtn = MakeUI<UIButton>("Play", [this]()
        {
            SetViewMode(m_ViewMode == EditorViewMode::Play ? EditorViewMode::Design : EditorViewMode::Play);
        });
        m_PlayBtn->StyleClasses.push_back("compact");
        m_PlayBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_PlayBtn);

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        // Resolution dropdown + Zoom controls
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
        artDrop->FixedSize = { 112.0f, 26.0f };
        artDrop->VAlign = UIAlignment::Center;
        bar->AddChild(artDrop);

        addFlatBtn(EditorIcon::ZoomOut, "Zoom Out", [this]()
        {
            m_StageZoom = std::clamp(m_StageZoom * 0.9f, 0.25f, 3.0f);
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
            UpdateZoomLabel();
        });
        m_ZoomLabel = MakeUI<UILabel>("100%", 12.5f);
        m_ZoomLabel->VAlign = UIAlignment::Center;
        m_ZoomLabel->InlineStyle.TextToken = "$TextMuted";
        bar->AddChild(m_ZoomLabel);
        addFlatBtn(EditorIcon::ZoomIn, "Zoom In", [this]()
        {
            m_StageZoom = std::clamp(m_StageZoom * 1.1f, 0.25f, 3.0f);
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
            UpdateZoomLabel();
        });
        addFlatBtn(EditorIcon::ResetView, "Reset Pan & Zoom (100%)", [this]()
        {
            m_StagePan = { 0.0f, 0.0f };
            m_StageZoom = 1.0f;
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
            UpdateZoomLabel();
        });

        root->AddChild(bar);

        // Stage canvas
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
        m_ArtboardFrame->InlineStyle.ShadowColor = UIColor{ 0.0f, 0.0f, 0.0f, 0.55f };
        m_ArtboardFrame->InlineStyle.ShadowBlur = 24.0f;
        m_ArtboardFrame->InlineStyle.ShadowOffset = { 0.0f, 8.0f };
        m_ArtboardFrame->ClipChildren = true;

        m_DocHost = MakeUI<UIOverlayBox>();
        m_DocHost->WidthMode = UISizeMode::Fill;
        m_DocHost->HeightMode = UISizeMode::Fill;
        m_ArtboardFrame->AddChild(m_DocHost);
        m_StageContainer->AddChild(m_ArtboardFrame);

        m_StageInteraction = MakeUI<EditorStageOverlay>(
            nullptr, m_ArtboardFrame.get(), &m_Selected, &m_StagePan, &m_StageZoom,
            [this](UIElement* picked) { SelectElement(picked); },
            [this]() { PushUndoSnapshot(); },
            [this]() { RebuildInspector(); },
            [this]() { UpdateZoomLabel(); });
        m_StageContainer->AddChild(m_StageInteraction);

        root->AddChild(m_StageContainer);
        return root;
    }

    Ref<UIElement> UIEditorWorkspace::BuildCodePanel()
    {
        auto pane = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        pane->WidthMode = UISizeMode::Fill;
        pane->HeightMode = UISizeMode::Fill;
        pane->Padding = UIThickness::All(8.0f);

        auto hdr = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
        m_PathInput = MakeUI<UITextInput>(m_CurrentPath.string(), "screen.nui");
        m_PathInput->WidthMode = UISizeMode::Fixed;
        m_PathInput->FixedSize = { 180.0f, 26.0f };
        m_PathInput->VAlign = UIAlignment::Center;
        hdr->AddChild(m_PathInput);

        auto loadBtn = MakeUI<UIButton>("Load", [this]() { LoadDocument(m_PathInput->Text); });
        loadBtn->StyleClasses.push_back("compact");
        loadBtn->VAlign = UIAlignment::Center;
        hdr->AddChild(loadBtn);

        hdr->AddChild(MakeUI<UISpacer>(1.0f));

        auto syncBtn = MakeUI<UIButton>("Refresh XML", [this]() { RefreshCodeView(); });
        syncBtn->StyleClasses.push_back("compact");
        syncBtn->VAlign = UIAlignment::Center;
        hdr->AddChild(syncBtn);

        auto applyBtn = MakeUI<UIButton>("Apply XML to Canvas", [this]()
        {
            if (!m_CodeEditor) return;
            std::string err;
            if (Ref<UIElement> parsed = UIMarkup::LoadXmlString(m_CodeEditor->Text, &err))
            {
                PushUndoSnapshot();
                AttachDocument(parsed);
                SetStatus("Applied XML to Canvas.");
            }
            else
            {
                SetStatus("XML error: " + err);
            }
        });
        applyBtn->StyleVariant = "primary";
        applyBtn->StyleClasses.push_back("compact");
        applyBtn->VAlign = UIAlignment::Center;
        hdr->AddChild(applyBtn);
        pane->AddChild(hdr);

        m_CodeEditor = MakeUI<UITextArea>("", "<DockPanel>...</DockPanel>");
        m_CodeEditor->WidthMode = UISizeMode::Fill;
        m_CodeEditor->HeightMode = UISizeMode::Fill;
        pane->AddChild(m_CodeEditor);
        return pane;
    }

    Ref<UIElement> UIEditorWorkspace::BuildAddElementPanel()
    {
        auto root = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;
        root->Padding = UIThickness::All(6.0f);

        auto search = MakeUI<UITextInput>("", "Search elements...");
        search->WidthMode = UISizeMode::Fill;
        search->OnChanged = [this](const std::string& q) { m_PaletteFilter = q; RebuildPalette(); };
        root->AddChild(search);

        auto scroll = MakeUI<UIScrollView>();
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        m_PaletteList = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        m_PaletteList->WidthMode = UISizeMode::Fill;
        scroll->AddChild(m_PaletteList);
        root->AddChild(scroll);

        RebuildPalette();
        return root;
    }

    void UIEditorWorkspace::RebuildPalette()
    {
        if (!m_PaletteList) return;
        m_PaletteList->ClearChildren();

        const std::string filterLow = ToLowerStr(m_PaletteFilter);

        auto addGroup = [&](const char* heading, std::initializer_list<std::pair<EditorIcon, const char*>> items)
        {
            std::vector<std::pair<EditorIcon, const char*>> matched;
            for (const auto& it : items)
            {
                if (filterLow.empty() || ToLowerStr(it.second).find(filterLow) != std::string::npos)
                    matched.push_back(it);
            }
            if (matched.empty()) return;

            auto sec = MakeUI<UICollapsingHeader>(heading, true);
            auto grid = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Star(1.0f), UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 5.0f, 5.0f);
            grid->AutoFlow = true;
            grid->WidthMode = UISizeMode::Fill;
            for (const auto& [ic, tag] : matched)
            {
                grid->AddChild(MakeUI<PaletteTileButton>(ic, tag, [this, t = std::string(tag)]()
                {
                    AddWidgetToSelected(t);
                }));
            }
            sec->AddContent(grid);
            m_PaletteList->AddChild(sec);
        };

        addGroup("Panels and Layout", {
            { EditorIcon::LayoutVStack,  "VStack" },
            { EditorIcon::LayoutHStack,  "HStack" },
            { EditorIcon::LayoutGrid,    "Grid" },
            { EditorIcon::LayoutDock,    "DockPanel" },
            { EditorIcon::LayoutCanvas,  "Canvas" },
            { EditorIcon::LayoutOverlay, "Overlay" },
            { EditorIcon::LayoutScroll,  "ScrollView" },
            { EditorIcon::LayoutSpacer,  "Spacer" }
        });
        addGroup("Basic Input", {
            { EditorIcon::WidgetLabel,    "Label" },
            { EditorIcon::WidgetButton,   "Button" },
            { EditorIcon::WidgetInput,    "TextInput" },
            { EditorIcon::WidgetSlider,   "Slider" },
            { EditorIcon::WidgetToggle,   "ToggleSwitch" },
            { EditorIcon::WidgetCheck,    "CheckBox" },
            { EditorIcon::WidgetProgress, "ProgressBar" },
            { EditorIcon::WidgetBadge,    "Badge" }
        });
    }

    Ref<UIElement> UIEditorWorkspace::BuildNavigatorPanel()
    {
        auto pane = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        pane->WidthMode = UISizeMode::Fill;
        pane->HeightMode = UISizeMode::Fill;
        pane->Padding = UIThickness::All(6.0f);

        auto filterRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        auto filterInput = MakeUI<UITextInput>("", "Filter hierarchy...");
        filterInput->WidthMode = UISizeMode::Fill;
        filterInput->OnChanged = [this](const std::string& q) { m_LayerFilter = q; RebuildHierarchy(); };
        filterRow->AddChild(filterInput);
        filterRow->AddChild(MakeUI<StudioIconButton>(EditorIcon::Duplicate, "Duplicate (Ctrl+D)", [this]() { DuplicateSelected(); }, false, 26.0f));
        filterRow->AddChild(MakeUI<StudioIconButton>(EditorIcon::Trash, "Delete (Del)", [this]() { DeleteSelected(); }, false, 26.0f));
        pane->AddChild(filterRow);

        m_TreeView = MakeUI<UITreeView>();
        m_TreeView->WidthMode = UISizeMode::Fill;
        m_TreeView->HeightMode = UISizeMode::Fill;
        m_TreeView->RowHeight = 25.0f;
        m_TreeView->ShowTagDots = false;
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
        pane->AddChild(m_TreeView);
        return pane;
    }

    Ref<UIElement> UIEditorWorkspace::BuildPropertiesPanel()
    {
        auto root = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;
        root->Padding = UIThickness::All(6.0f);

        auto search = MakeUI<UITextInput>("", "Search properties...");
        search->WidthMode = UISizeMode::Fill;
        search->OnChanged = [this](const std::string& q) { m_PropFilter = q; RebuildInspector(); };
        root->AddChild(search);

        auto scroll = MakeUI<UIScrollView>();
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        m_InspectorList = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        m_InspectorList->WidthMode = UISizeMode::Fill;
        scroll->AddChild(m_InspectorList);
        root->AddChild(scroll);
        return root;
    }

    Ref<UIElement> UIEditorWorkspace::BuildThemePanel()
    {
        auto scroll = MakeUI<UIScrollView>();
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        scroll->Padding = UIThickness::All(8.0f);
        m_ThemeList = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        m_ThemeList->WidthMode = UISizeMode::Fill;
        scroll->AddChild(m_ThemeList);
        RebuildThemePanel();
        return scroll;
    }

    void UIEditorWorkspace::SetViewMode(EditorViewMode mode)
    {
        m_ViewMode = mode;
        const bool isPlay = (mode == EditorViewMode::Play);
        if (m_PlayBtn)
        {
            m_PlayBtn->SetText(isPlay ? "Stop" : "Play");
            m_PlayBtn->StyleVariant = isPlay ? "primary" : "";
        }
        if (m_StageInteraction)
            m_StageInteraction->Visible = !isPlay;

        if (mode == EditorViewMode::Code)
        {
            RefreshCodeView();
            if (m_DockSpace)
            {
                if (auto n = m_DockSpace->FindNodeByPanelTitle("XML Code"); n && n->TabPanel)
                {
                    for (size_t i = 0; i < n->TabPanel->GetTabCount(); ++i)
                        if (n->TabPanel->GetTabTitle(i) == "XML Code")
                            n->TabPanel->SetActiveTab(i);
                }
            }
        }
        SetStatus(isPlay ? "Play mode: interact directly with your UI." : "Design mode: click to select, drag handles to resize.");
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
        if (!doc) doc = MakeUI<UICanvas>();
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
        SetStatus(m_LightTheme ? "Switched to Light theme." : "Switched to Dark theme.");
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

    void UIEditorWorkspace::UpdateZoomLabel()
    {
        if (m_ZoomLabel)
            m_ZoomLabel->Text = std::to_string(static_cast<int>(std::round(m_StageZoom * 100.0f))) + "%";
    }

    void UIEditorWorkspace::RebuildHierarchy()
    {
        if (!m_TreeView) return;
        m_TreeNodeMap.clear();
        if (!m_DocRoot) { m_TreeView->SetNodes({}); return; }

        const UIRegistry& reg = UIRegistry::Get();
        UIElement* sel = m_Selected.Lock().get();
        uint64_t selectedTreeId = 0;
        const std::string filterLow = ToLowerStr(m_LayerFilter);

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
            // Noesis-style: crisp per-widget vector icon, NO green dots, NO unreadable gray badges!
            const EditorIcon ic = IconForTag(tag);
            node.OnPaintIcon = [ic](UIDrawList& dl, UIVec2 center, float size, UIColor col)
            {
                DrawEditorIcon(dl, ic, center, size, col);
            };
            node.IsFolder = false;
            node.Expanded = true;
            node.HasVisibilityToggle = true;
            node.IsVisible = (el->Visibility == UIVisibility::Visible);
            node.IsVisibleInHierarchy = node.IsVisible;
            node.TagColor = isCont
                ? UIColor{ 0.431f, 0.702f, 1.000f, 1.0f }  // crisp blue for layout containers
                : UIColor{ 0.780f, 0.780f, 0.820f, 1.0f }; // crisp silver for controls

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
                const bool selfMatch = ToLowerStr(node.Label).find(filterLow) != std::string::npos ||
                                       ToLowerStr(tag).find(filterLow) != std::string::npos;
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
            m_InspectorList->AddChild(MakeUI<UILabel>("Select an element to edit its properties.", 13.0f));
            return;
        }

        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        const UIRegistry& reg = UIRegistry::Get();
        const std::string_view tag = reg.GetTagName(*sel);
        WeakRef<UIElement> weakSel(sel);
        const std::string filterLow = ToLowerStr(m_PropFilter);

        // Noesis-style header: [Icon] TagType  [Name Input]
        auto hdr = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
        hdr->WidthMode = UISizeMode::Fill;
        hdr->Padding = UIThickness::Symmetric(4.0f, 2.0f);

        auto ic = MakeUI<InlineTagIcon>(IconForTag(tag));
        ic->VAlign = UIAlignment::Center;
        hdr->AddChild(ic);

        auto tagLbl = MakeUI<UILabel>(std::string(tag), 13.0f);
        tagLbl->VAlign = UIAlignment::Center;
        tagLbl->InlineStyle.TextToken = "$TextMuted";
        hdr->AddChild(tagLbl);

        auto nameField = MakeUI<UITextInput>(sel->Name, "Name");
        nameField->WidthMode = UISizeMode::Fill;
        nameField->OnChanged = [this, weakSel](const std::string& v)
        {
            if (Ref<UIElement> t = weakSel.Lock()) { t->Name = v; RebuildHierarchy(); }
        };
        hdr->AddChild(nameField);
        m_InspectorList->AddChild(hdr);

        auto matchProp = [&](std::string_view name) -> bool
        {
            return filterLow.empty() || ToLowerStr(name).find(filterLow) != std::string::npos;
        };

        auto makeRow = [](const std::string& label, const Ref<UIElement>& control) -> Ref<UIGrid>
        {
            auto row = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(72.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 8.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(label, 12.5f);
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

        // --- 1. Content ---
        auto contentSec = MakeUI<UICollapsingHeader>("Content", true);
        bool hasContent = false;
        if (auto* l = dynamic_cast<UILabel*>(sel.get()))
        {
            if (matchProp("Text"))
            {
                hasContent = true;
                auto ti = MakeUI<UITextInput>(l->Text, "Text"); ti->WidthMode = UISizeMode::Fill;
                ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UILabel*>(t.get())->Text = v; };
                contentSec->AddContent(makeRow("Text", ti));
            }
            if (matchProp("Font Size"))
            {
                hasContent = true;
                contentSec->AddContent(makeRow("Font Size", makeDrag(l->FontSizeOverride, 0.5f, 0.0f, 96.0f, "{:.0f} px",
                    [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UILabel*>(t.get())->FontSizeOverride = v; })));
            }
        }
        else if (auto* b = dynamic_cast<UIButton*>(sel.get()))
        {
            if (matchProp("Text"))
            {
                hasContent = true;
                auto ti = MakeUI<UITextInput>(b->GetText(), "Label"); ti->WidthMode = UISizeMode::Fill;
                ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UIButton*>(t.get())->SetText(v); };
                contentSec->AddContent(makeRow("Text", ti));
            }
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

        // --- 2. Layout ---
        auto layoutSec = MakeUI<UICollapsingHeader>("Layout", true);
        bool hasLayout = false;

        if (matchProp("Width"))
        {
            hasLayout = true;
            auto wRow = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(74.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 4.0f, 0.0f);
            wRow->AutoFlow = true; wRow->WidthMode = UISizeMode::Fill;
            auto wMode = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Auto", "Px", "Fill" }, static_cast<int>(sel->WidthMode),
                [weakSel](int idx) { if (auto t = weakSel.Lock()) t->WidthMode = static_cast<UISizeMode>(idx); });
            wMode->MinSize = { 0.0f, 24.0f }; wMode->WidthMode = UISizeMode::Fill;
            const float initW = sel->FixedSize.x > 0.0f ? sel->FixedSize.x : (sel->GetBounds().Width() > 0.0f ? sel->GetBounds().Width() : m_ArtboardSize.x);
            auto wVal = makeDrag(initW, 1.0f, 0.0f, 2000.0f, "{:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) { t->WidthMode = UISizeMode::Fixed; t->FixedSize.x = v; } });
            wVal->WidthMode = UISizeMode::Fill;
            wRow->AddChild(wMode); wRow->AddChild(wVal);
            layoutSec->AddContent(makeRow("Width", wRow));
        }

        if (matchProp("Height"))
        {
            hasLayout = true;
            auto hRow = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(74.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 4.0f, 0.0f);
            hRow->AutoFlow = true; hRow->WidthMode = UISizeMode::Fill;
            auto hMode = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Auto", "Px", "Fill" }, static_cast<int>(sel->HeightMode),
                [weakSel](int idx) { if (auto t = weakSel.Lock()) t->HeightMode = static_cast<UISizeMode>(idx); });
            hMode->MinSize = { 0.0f, 24.0f }; hMode->WidthMode = UISizeMode::Fill;
            const float initH = sel->FixedSize.y > 0.0f ? sel->FixedSize.y : (sel->GetBounds().Height() > 0.0f ? sel->GetBounds().Height() : m_ArtboardSize.y);
            auto hVal = makeDrag(initH, 1.0f, 0.0f, 2000.0f, "{:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) { t->HeightMode = UISizeMode::Fixed; t->FixedSize.y = v; } });
            hVal->WidthMode = UISizeMode::Fill;
            hRow->AddChild(hMode); hRow->AddChild(hVal);
            layoutSec->AddContent(makeRow("Height", hRow));
        }

        if (matchProp("Horizontal Alignment"))
        {
            hasLayout = true;
            auto hAlignBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
            const std::pair<EditorIcon, UIAlignment> hAligns[4] = {
                { EditorIcon::AlignLeft, UIAlignment::Start },
                { EditorIcon::AlignCenterH, UIAlignment::Center },
                { EditorIcon::AlignRight, UIAlignment::End },
                { EditorIcon::AlignStretchH, UIAlignment::Stretch }
            };
            for (const auto& [aic, al] : hAligns)
            {
                hAlignBar->AddChild(MakeUI<StudioIconButton>(aic, "Horizontal Alignment", [this, weakSel, al]()
                {
                    if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->HAlign = al; RebuildInspector(); }
                }, sel->HAlign == al, 26.0f));
            }
            layoutSec->AddContent(makeRow("H Align", hAlignBar));
        }

        if (matchProp("Vertical Alignment"))
        {
            hasLayout = true;
            auto vAlignBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
            const std::pair<EditorIcon, UIAlignment> vAligns[4] = {
                { EditorIcon::AlignTop, UIAlignment::Start },
                { EditorIcon::AlignCenterV, UIAlignment::Center },
                { EditorIcon::AlignBottom, UIAlignment::End },
                { EditorIcon::AlignStretchV, UIAlignment::Stretch }
            };
            for (const auto& [aic, al] : vAligns)
            {
                vAlignBar->AddChild(MakeUI<StudioIconButton>(aic, "Vertical Alignment", [this, weakSel, al]()
                {
                    if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->VAlign = al; RebuildInspector(); }
                }, sel->VAlign == al, 26.0f));
            }
            layoutSec->AddContent(makeRow("V Align", vAlignBar));
        }

        if (matchProp("Padding"))
        {
            hasLayout = true;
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
        }

        if (matchProp("Margin"))
        {
            hasLayout = true;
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
        }

        if (sel->GetParent() && dynamic_cast<UIDockPanel*>(sel->GetParent()) != nullptr && matchProp("Dock"))
        {
            hasLayout = true;
            auto dockDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Left", "Top", "Right", "Bottom", "Fill" }, static_cast<int>(sel->Dock),
                [weakSel](int idx) { if (auto t = weakSel.Lock()) t->Dock = static_cast<UIDock>(idx); });
            layoutSec->AddContent(makeRow("Dock", dockDrop));
        }
        if (sel->GetParent() && dynamic_cast<UICanvas*>(sel->GetParent()) != nullptr && matchProp("Anchor"))
        {
            hasLayout = true;
            auto anchorGrid = MakeUI<AnchorGridWidget>([this, weakSel](UIAnchorPreset p)
            {
                if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->SetAnchorPreset(p, t->AnchorOffsets); }
            });
            layoutSec->AddContent(makeRow("Anchor", anchorGrid));
        }
        if (hasLayout) m_InspectorList->AddChild(layoutSec);

        // --- 3. Appearance ---
        auto appSec = MakeUI<UICollapsingHeader>("Appearance", true);
        bool hasApp = false;

        if (matchProp("Visibility"))
        {
            hasApp = true;
            auto visDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Visible", "Hidden", "Collapsed" }, static_cast<int>(sel->Visibility),
                [this, weakSel](int idx)
                {
                    if (auto t = weakSel.Lock()) { t->Visibility = static_cast<UIVisibility>(idx); RebuildHierarchy(); }
                });
            appSec->AddContent(makeRow("Visibility", visDrop));
        }
        if (matchProp("Opacity"))
        {
            hasApp = true;
            appSec->AddContent(makeRow("Opacity", MakeUI<UISlider>(sel->Opacity, 0.0f, 1.0f,
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->Opacity = v; })));
        }
        if (matchProp("Fill Background"))
        {
            hasApp = true;
            appSec->AddContent(makeRow("Fill", MakeUI<UIToggleSwitch>("", sel->DrawBackground,
                [weakSel](bool v) { if (auto t = weakSel.Lock()) t->DrawBackground = v; })));
        }
        if (matchProp("Background Color"))
        {
            hasApp = true;
            const UIColor initFill = sel->InlineStyle.FillColor.value_or(UIColor{ 0.169f, 0.169f, 0.180f, 1.0f });
            appSec->AddContent(makeRow("Color", MakeUI<UIColorEdit>(ctx, initFill, [weakSel](const UIColor& c)
            {
                if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.FillToken.clear(); t->InlineStyle.FillColor = c; }
            })));
        }
        if (matchProp("Tokens Swatches"))
        {
            hasApp = true;
            auto tokRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            for (const char* tok : { "Surface0", "Surface1", "Surface2", "Accent", "Success", "Warning", "Danger" })
            {
                auto sw = MakeUI<UIButton>("", [weakSel, name = std::string("$") + tok]()
                {
                    if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.FillColor.reset(); t->InlineStyle.FillToken = name; }
                });
                sw->WidthMode = UISizeMode::Fixed; sw->HeightMode = UISizeMode::Fixed;
                sw->FixedSize = { 21.0f, 21.0f };
                sw->InlineStyle.FillToken = std::string("$") + tok;
                sw->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
                sw->Tooltip = std::string("$") + tok;
                tokRow->AddChild(sw);
            }
            appSec->AddContent(makeRow("Tokens", tokRow));
        }
        if (matchProp("Corner Radius"))
        {
            hasApp = true;
            const float initRad = sel->InlineStyle.CornerRadius ? sel->InlineStyle.CornerRadius->TopLeft : 4.0f;
            appSec->AddContent(makeRow("Radius", makeDrag(initRad, 0.5f, 0.0f, 64.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->InlineStyle.CornerRadius = UICornerRadius::All(v); })));
        }
        if (hasApp) m_InspectorList->AddChild(appSec);

        // --- 4. Styling ---
        if (matchProp("Classes Styling"))
        {
            auto stySec = MakeUI<UICollapsingHeader>("Styling", true);
            auto chips = MakeUI<UIWrapBox>(4.0f, 4.0f);
            chips->WidthMode = UISizeMode::Fill;
            for (const char* cls : { "primary", "danger", "success", "warning", "compact", "pill", "elevated" })
            {
                const bool active = std::find(sel->StyleClasses.begin(), sel->StyleClasses.end(), cls) != sel->StyleClasses.end();
                auto chip = MakeUI<UIButton>(cls, [this, weakSel, c = std::string(cls)]()
                {
                    if (Ref<UIElement> t = weakSel.Lock())
                    {
                        PushUndoSnapshot();
                        auto it = std::find(t->StyleClasses.begin(), t->StyleClasses.end(), c);
                        if (it != t->StyleClasses.end()) t->StyleClasses.erase(it);
                        else t->StyleClasses.push_back(c);
                        RebuildInspector();
                    }
                });
                chip->StyleClasses.push_back("compact");
                if (active) chip->StyleVariant = "primary";
                chips->AddChild(chip);
            }
            stySec->AddContent(makeRow("Classes", chips));
            m_InspectorList->AddChild(stySec);
        }
    }

    void UIEditorWorkspace::RebuildThemePanel()
    {
        if (!m_ThemeList) return;
        m_ThemeList->ClearChildren();
        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        if (!ctx || !ctx->GetTheme()) return;

        auto info = MakeUI<UILabel>("Live theme tokens update every bound element immediately.", 12.5f);
        info->InlineStyle.TextToken = "$TextMuted";
        m_ThemeList->AddChild(info);

        const Ref<UITheme> theme = ctx->GetTheme();
        for (const char* tok : { "Background", "Surface0", "Surface1", "Surface2", "Border", "Accent", "Success", "Warning", "Danger", "Text", "TextMuted" })
        {
            auto row = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(84.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 6.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(tok, 12.5f);
            lbl->VAlign = UIAlignment::Center;
            lbl->InlineStyle.TextToken = "$TextMuted";
            row->AddChild(lbl);
            const UIColor cur = theme->GetToken(tok);
            row->AddChild(MakeUI<UIColorEdit>(ctx, cur, [ctx, key = std::string(tok)](const UIColor& c)
            {
                if (ctx && ctx->GetTheme())
                    ctx->GetTheme()->SetToken(key, c);
            }));
            m_ThemeList->AddChild(row);
        }
    }

    void UIEditorWorkspace::AddWidgetToSelected(std::string_view tagName)
    {
        if (!m_DocRoot) return;
        Ref<UIElement> created = UIRegistry::Get().Create(tagName);
        if (!created) return;

        if (auto* l = dynamic_cast<UILabel*>(created.get()))            l->Text = "Label";
        else if (auto* b = dynamic_cast<UIButton*>(created.get()))      b->SetText("Button");
        else if (auto* ti = dynamic_cast<UITextInput*>(created.get()))  ti->Placeholder = "Type here...";
        else if (auto* cb = dynamic_cast<UICheckBox*>(created.get()))   cb->Label = "Option";
        else if (auto* bd = dynamic_cast<UIBadge*>(created.get()))      bd->SetText("NEW");
        else if (auto* sl = dynamic_cast<UISlider*>(created.get()))     sl->Value = 0.5f;
        else if (auto* pb = dynamic_cast<UIProgressBar*>(created.get())) pb->SetFraction(0.5f);
        else if (IsContainerTag(tagName))
        {
            created->DrawBackground = true;
            created->InlineStyle.FillToken = "$Surface1";
            created->InlineStyle.CornerRadius = UICornerRadius::All(6.0f);
            created->Padding = UIThickness::All(10.0f);
        }

        UIElement* target = m_Selected.Lock().get();
        if (!target) target = m_DocRoot.get();
        while (target && !IsContainerTag(UIRegistry::Get().GetTagName(*target)))
            target = target->GetParent();
        if (!target) target = m_DocRoot.get();

        if (dynamic_cast<UICanvas*>(target) != nullptr)
        {
            created->SetAnchorPreset(UIAnchorPreset::TopLeft, UIThickness{ 40.0f, 40.0f, 0.0f, 0.0f });
            if (created->WidthMode == UISizeMode::Fill) { created->WidthMode = UISizeMode::Fixed; created->FixedSize.x = 180.0f; }
            if (created->HeightMode == UISizeMode::Fill) { created->HeightMode = UISizeMode::Fixed; created->FixedSize.y = 40.0f; }
        }

        PushUndoSnapshot();
        target->AddChild(created);
        SelectElement(created.get());
        RefreshCodeView();
        SetStatus("Added <" + std::string(tagName) + ">");
    }

    void UIEditorWorkspace::DuplicateSelected()
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || sel == m_DocRoot || !sel->GetParent()) return;
        const std::string xml = UIMarkup::SaveXmlString(*sel);
        if (Ref<UIElement> clone = UIMarkup::LoadXmlString(xml))
        {
            if (!clone->Name.empty()) clone->Name += "_Copy";
            if (dynamic_cast<UICanvas*>(sel->GetParent()) != nullptr)
            {
                clone->AnchorOffsets.Left += 18.0f;
                clone->AnchorOffsets.Top  += 18.0f;
            }
            PushUndoSnapshot();
            sel->GetParent()->AddChild(clone);
            SelectElement(clone.get());
            RefreshCodeView();
            SetStatus("Duplicated element.");
        }
    }

    void UIEditorWorkspace::DeleteSelected()
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || sel == m_DocRoot) return;
        if (UIElement* parent = sel->GetParent())
        {
            PushUndoSnapshot();
            parent->RemoveChild(sel);
            SelectElement(parent);
            RefreshCodeView();
            SetStatus("Deleted element.");
        }
    }

    void UIEditorWorkspace::SetStatus(std::string msg)
    {
        if (m_StatusLabel) m_StatusLabel->Text = std::move(msg);
    }

    void UIEditorWorkspace::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(static_cast<uint8_t>(m_ViewMode), m_LightTheme, m_ArtboardSize.x, m_ArtboardSize.y, m_StageZoom);
    }
}

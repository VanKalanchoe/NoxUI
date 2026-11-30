#include "NoxUIEditor/UIEditorWorkspace.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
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
                   tag == "Panel"  || tag == "Box" || tag == "Element";
        }

        std::string ToLowerStr(std::string_view sv)
        {
            std::string out;
            out.reserve(sv.size());
            for (char c : sv)
                out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            return out;
        }

        std::string FormatSec(float t)
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.2fs", static_cast<double>(t));
            return buf;
        }

        void ApplyAnimValueToElement(UIElement& el, UIAnimProp prop, float val)
        {
            switch (prop)
            {
            case UIAnimProp::Opacity:    el.Opacity = std::clamp(val, 0.0f, 1.0f); break;
            case UIAnimProp::TranslateX: el.RenderTransform.Translate.x = val; break;
            case UIAnimProp::TranslateY: el.RenderTransform.Translate.y = val; break;
            case UIAnimProp::ScaleX:     el.RenderTransform.Scale.x = std::max(0.01f, val); break;
            case UIAnimProp::ScaleY:     el.RenderTransform.Scale.y = std::max(0.01f, val); break;
            case UIAnimProp::Width:      el.WidthMode = UISizeMode::Fixed; el.FixedSize.x = std::max(4.0f, val); break;
            case UIAnimProp::Height:     el.HeightMode = UISizeMode::Fixed; el.FixedSize.y = std::max(4.0f, val); break;
            }
        }

        float ReadAnimValueFromElement(const UIElement& el, UIAnimProp prop)
        {
            switch (prop)
            {
            case UIAnimProp::Opacity:    return el.Opacity;
            case UIAnimProp::TranslateX: return el.RenderTransform.Translate.x;
            case UIAnimProp::TranslateY: return el.RenderTransform.Translate.y;
            case UIAnimProp::ScaleX:     return el.RenderTransform.Scale.x;
            case UIAnimProp::ScaleY:     return el.RenderTransform.Scale.y;
            case UIAnimProp::Width:      return el.FixedSize.x > 0.0f ? el.FixedSize.x : el.GetBounds().Width();
            case UIAnimProp::Height:     return el.FixedSize.y > 0.0f ? el.FixedSize.y : el.GetBounds().Height();
            }
            return 1.0f;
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
                FixedSize = { 22.0f, 22.0f };
                DrawBackground = false;
                HitTestMode = UIHitTestMode::None;
            }
            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                DrawEditorIcon(dl, Icon, GetBounds().Center(), 18.0f, theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f }));
            }
            void HashState(UIStateHasher& h) const override { UIElement::HashState(h); h(static_cast<uint8_t>(Icon)); }
        };

        // Subtle Noesis-style dot-grid backdrop behind the artboard.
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
                    for (float x = startX; x < b.Max.x; x += step)
                        IconRect(dl, { x, y }, { x + 1.5f, y + 1.5f }, dotCol);
            }
        };

        // Stage container that arranges FixedSize children (like the Artboard) at their true unclamped dimensions
        // centered in the viewport, so 1280x720 / 1920x1080 artboards and resize handles never get squashed by panel width.
        class StageCanvasBox final : public UIOverlayBox
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(StageCanvasBox); }
        protected:
            void ArrangeChildren(const UIRect& contentRect) override
            {
                for (const auto& child : GetChildren())
                {
                    if (!child->Visible) continue;
                    UIRect r = contentRect;
                    if (child->WidthMode == UISizeMode::Fixed)
                    {
                        const float w = child->FixedSize.x;
                        r.Min.x = contentRect.Min.x + (contentRect.Width() - w) * 0.5f;
                        r.Max.x = r.Min.x + w;
                    }
                    if (child->HeightMode == UISizeMode::Fixed)
                    {
                        const float h = child->FixedSize.y;
                        r.Min.y = contentRect.Min.y + (contentRect.Height() - h) * 0.5f;
                        r.Max.y = r.Min.y + h;
                    }
                    child->Arrange(r);
                }
            }
        };

        // Visual 3x3 Anchor Preset grid for Canvas children (HitTestMode::Self!).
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
                HitTestMode = UIHitTestMode::Self;
                Focusable = true;
            }

            UICursorShape GetCursorShape(const UIVec2&) const override { return UICursorShape::Hand; }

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

        // Interactive Noesis-style Animation Timeline canvas: tracks, time ruler, diamond keyframes, orange playhead scrub.
        class TimelineCanvasWidget final : public UIElement
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(TimelineCanvasWidget); }
            UIStoryboard* Storyboard = nullptr;
            std::function<void(float)> OnScrub;

            TimelineCanvasWidget(UIStoryboard* sb, std::function<void(float)> onScrub)
                : Storyboard(sb), OnScrub(std::move(onScrub))
            {
                WidthMode = UISizeMode::Fill;
                HeightMode = UISizeMode::Fill;
                DrawBackground = false;
                HitTestMode = UIHitTestMode::Self;
                ClipChildren = true;
            }

            UICursorShape GetCursorShape(const UIVec2& pos) const override
            {
                const UIRect& b = GetBounds();
                return (pos.x >= b.Min.x + kLabelColW) ? UICursorShape::ResizeEW : UICursorShape::Default;
            }

            bool OnPointerDown(const UIPointerEvent& e) override
            {
                if (e.Button != UIMouseButton::Left || !Storyboard) return false;
                if (e.Position.x >= GetBounds().Min.x + kLabelColW)
                {
                    m_Scrubbing = true;
                    ScrubToX(e.Position.x);
                    return true;
                }
                return false;
            }

            bool OnPointerMove(const UIPointerEvent& e) override
            {
                if (m_Scrubbing)
                {
                    ScrubToX(e.Position.x);
                    return true;
                }
                return false;
            }

            bool OnPointerUp(const UIPointerEvent&) override
            {
                if (m_Scrubbing)
                {
                    m_Scrubbing = false;
                    return true;
                }
                return false;
            }

            void OnPaint(UIDrawList& dl, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                if (b.Width() < 40.0f || b.Height() < 24.0f || !Storyboard) return;

                const UIColor bg = theme.GetToken("InputBg", { 0.078f, 0.078f, 0.086f, 1.0f });
                const UIColor surf0 = theme.GetToken("Surface0", { 0.125f, 0.125f, 0.133f, 1.0f });
                const UIColor surf1 = theme.GetToken("Surface1", { 0.169f, 0.169f, 0.180f, 1.0f });
                const UIColor border = theme.GetToken("Border", { 0.220f, 0.220f, 0.239f, 1.0f });
                const UIColor text = theme.GetToken("Text", { 0.918f, 0.918f, 0.937f, 1.0f });
                const UIColor muted = theme.GetToken("TextMuted", { 0.650f, 0.650f, 0.690f, 1.0f });
                const UIColor accent = theme.GetToken("Accent", { 0.216f, 0.580f, 1.0f, 1.0f });
                const UIColor playheadCol{ 0.95f, 0.58f, 0.18f, 1.0f }; // Noesis orange playhead!

                dl.PushClipRect(b.Min, b.Max);
                IconRect(dl, b.Min, b.Max, bg);

                const float trackX0 = b.Min.x + kLabelColW;
                const float trackW = std::max(40.0f, b.Max.x - trackX0 - 32.0f);
                const float dur = std::max(0.25f, Storyboard->Duration);

                // Left track header column
                IconRect(dl, b.Min, { trackX0, b.Max.y }, surf0);
                // Top ruler bar
                IconRect(dl, { b.Min.x, b.Min.y }, { b.Max.x, b.Min.y + kRulerH }, surf1);
                IconLine(dl, { b.Min.x, b.Min.y + kRulerH }, { b.Max.x, b.Min.y + kRulerH }, border, 1.0f);
                IconLine(dl, { trackX0, b.Min.y }, { trackX0, b.Max.y }, border, 1.0f);

                dl.AddText(Storyboard->Name, nullptr, { b.Min.x + 10.0f, b.Min.y + 5.0f }, 14.5f, text);

                // Time ticks (every 0.5s)
                const int steps = std::max(2, static_cast<int>(std::ceil(dur / 0.5f)));
                for (int i = 0; i <= steps; ++i)
                {
                    const float t = static_cast<float>(i) * 0.5f;
                    if (t > dur + 0.001f) break;
                    const float x = trackX0 + (t / dur) * trackW;
                    IconLine(dl, { x, b.Min.y + kRulerH - 7.0f }, { x, b.Min.y + kRulerH }, muted, 1.0f);
                    IconLine(dl, { x, b.Min.y + kRulerH }, { x, b.Max.y }, { border.r, border.g, border.b, 0.35f }, 1.0f);
                    char lbl[16];
                    std::snprintf(lbl, sizeof(lbl), "%.1fs", static_cast<double>(t));
                    dl.AddText(lbl, nullptr, { x + 4.0f, b.Min.y + 5.0f }, 13.5f, muted);
                }

                // Tracks + diamond keyframes
                float y = b.Min.y + kRulerH;
                if (Storyboard->Tracks.empty())
                {
                    dl.AddText("Select an element and click + Keyframe to animate.", nullptr,
                               { trackX0 + 14.0f, y + 14.0f }, 14.5f, muted);
                }
                else
                {
                    for (size_t i = 0; i < Storyboard->Tracks.size(); ++i)
                    {
                        if (y > b.Max.y) break;
                        const UIAnimationTrack& tr = Storyboard->Tracks[i];
                        const float y1 = y + kRowH;
                        if ((i & 1u) != 0u)
                            IconRect(dl, { trackX0 + 1.0f, y }, { b.Max.x, y1 }, { 1.0f, 1.0f, 1.0f, 0.025f });
                        IconLine(dl, { b.Min.x, y1 }, { b.Max.x, y1 }, { border.r, border.g, border.b, 0.45f }, 1.0f);

                        // Track label
                        const std::string label = tr.TargetName + " . " + UIAnimPropName(tr.Property);
                        dl.PushClipRect({ b.Min.x + 6.0f, y }, { trackX0 - 4.0f, y1 });
                        dl.AddText(label, nullptr, { b.Min.x + 10.0f, y + 5.0f }, 14.5f, text);
                        dl.PopClipRect();

                        const float cy = (y + y1) * 0.5f;
                        // Connecting span bar between first and last keyframe
                        if (tr.Keyframes.size() >= 2)
                        {
                            const float xA = trackX0 + std::clamp(tr.Keyframes.front().Time / dur, 0.0f, 1.0f) * trackW;
                            const float xB = trackX0 + std::clamp(tr.Keyframes.back().Time / dur, 0.0f, 1.0f) * trackW;
                            IconRect(dl, { xA, cy - 2.0f }, { xB, cy + 2.0f }, { accent.r, accent.g, accent.b, 0.45f });
                        }
                        // Diamond keyframe markers
                        for (const UIKeyframe& kf : tr.Keyframes)
                        {
                            const float kx = trackX0 + std::clamp(kf.Time / dur, 0.0f, 1.0f) * trackW;
                            DrawEditorIcon(dl, EditorIcon::Keyframe, { kx, cy }, 11.0f, accent);
                        }
                        y = y1;
                    }
                }

                // Orange Playhead line + head
                const float px = trackX0 + std::clamp(Storyboard->CurrentTime / dur, 0.0f, 1.0f) * trackW;
                IconLine(dl, { px, b.Min.y }, { px, b.Max.y }, playheadCol, 1.75f);
                dl.AddRoundedRect({ px - 5.0f, b.Min.y + 2.0f }, { px + 5.0f, b.Min.y + 14.0f }, playheadCol, glm::vec4(2.0f));

                dl.PopClipRect();
            }

            void HashState(UIStateHasher& h) const override
            {
                UIElement::HashState(h);
                h(m_Scrubbing);
                if (Storyboard)
                {
                    h(Storyboard->CurrentTime, Storyboard->Duration, Storyboard->Playing, Storyboard->Tracks.size());
                    for (const auto& tr : Storyboard->Tracks)
                        h(tr.TargetName, static_cast<uint8_t>(tr.Property), tr.Keyframes.size());
                }
            }

        private:
            void ScrubToX(float x)
            {
                if (!Storyboard) return;
                const UIRect& b = GetBounds();
                const float trackX0 = b.Min.x + kLabelColW;
                const float trackW = std::max(40.0f, b.Max.x - trackX0 - 32.0f);
                const float u = std::clamp((x - trackX0) / trackW, 0.0f, 1.0f);
                const float t = u * std::max(0.25f, Storyboard->Duration);
                Storyboard->CurrentTime = t;
                if (OnScrub) OnScrub(t);
            }

            static constexpr float kLabelColW = 210.0f;
            static constexpr float kRulerH = 28.0f;
            static constexpr float kRowH = 28.0f;
            bool m_Scrubbing = false;
        };

        // Interactive Viewport Overlay:
        // - Resizes BOTH root artboard AND every child element in ANY container (with real OS resize cursors!)
        // - Draws Noesis-style Margin Callout pills (16) and Grid Track Guide lines + 1*/Auto pills!
        // - Supports drag-to-move (Canvas AnchorOffsets or layout Margin) + drag-and-drop from Add Element!
        class EditorStageOverlay final : public UIElement
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(EditorStageOverlay); }
            enum class Handle : int8_t { None = -1, NW = 0, N, NE, E, SE, S, SW, W, Move, Pan };

            EditorStageOverlay(
                UIElement* docRoot,
                UIElement* artboardFrame,
                UIVec2* artboardSizePtr,
                WeakRef<UIElement>* selectedPtr,
                UIVec2* panPtr,
                float* zoomPtr,
                std::function<void(UIElement*)> onSelect,
                std::function<void()> onBeforeMutate,
                std::function<void()> onAfterMutate,
                std::function<void()> onZoomChanged,
                std::function<void(const std::string&, UIElement*, UIVec2)> onDropAdd)
                : m_DocRoot(docRoot)
                , m_ArtboardFrame(artboardFrame)
                , m_ArtboardSizePtr(artboardSizePtr)
                , m_SelectedPtr(selectedPtr)
                , m_PanPtr(panPtr)
                , m_ZoomPtr(zoomPtr)
                , m_OnSelect(std::move(onSelect))
                , m_OnBeforeMutate(std::move(onBeforeMutate))
                , m_OnAfterMutate(std::move(onAfterMutate))
                , m_OnZoomChanged(std::move(onZoomChanged))
                , m_OnDropAdd(std::move(onDropAdd))
            {
                HitTestMode = UIHitTestMode::Self;
                DrawBackground = false;
                WidthMode = UISizeMode::Fill;
                HeightMode = UISizeMode::Fill;
                AcceptedDropType = "ADD_ELEMENT";
                OnDrop = [this](const UIDragPayload& payload) -> bool
                {
                    if (!m_OnDropAdd || payload.Text.empty()) return false;
                    const UIContext* ctx = UIContext::GetCurrent();
                    const UIVec2 screenPos = ctx ? ctx->GetLastMousePos() : GetBounds().Center();
                    const UIVec2 layoutPos = ScreenToLayout(screenPos);
                    UIElement* target = m_DocRoot ? FindDeepestEditableAt(m_DocRoot, layoutPos) : nullptr;
                    m_OnDropAdd(payload.Text, target ? target : m_DocRoot, layoutPos);
                    return true;
                };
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

            UICursorShape GetCursorShape(const UIVec2& pos) const override
            {
                if (m_ActiveHandle == Handle::Pan) return UICursorShape::Hand;
                if (m_SelectedPtr)
                {
                    if (Ref<UIElement> sel = m_SelectedPtr->Lock())
                    {
                        const UIRect sb = LayoutToScreen(sel->GetBounds());
                        const Handle h = (m_ActiveHandle != Handle::None) ? m_ActiveHandle : HitTestHandle(sb, pos);
                        switch (h)
                        {
                        case Handle::NW: case Handle::SE: return UICursorShape::ResizeNWSE;
                        case Handle::NE: case Handle::SW: return UICursorShape::ResizeNESW;
                        case Handle::E:  case Handle::W:  return UICursorShape::ResizeEW;
                        case Handle::N:  case Handle::S:  return UICursorShape::ResizeNS;
                        case Handle::Move:                return UICursorShape::Hand;
                        default: break;
                        }
                    }
                }
                return UICursorShape::Default;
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
                        const bool isCanvasChild = sel->GetParent() && dynamic_cast<UICanvas*>(sel->GetParent()) != nullptr;
                        if (isCanvasChild)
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
                        }
                        else if (std::abs(delta.x) > 3.0f || std::abs(delta.y) > 3.0f)
                        {
                            // In Stack/Grid/DockPanel, dragging body adjusts Left/Top Margin smoothly (Noesis-style!)
                            sel->Margin.Left = std::max(0.0f, std::round(m_DragStartMargin.Left + delta.x));
                            sel->Margin.Top  = std::max(0.0f, std::round(m_DragStartMargin.Top + delta.y));
                        }
                        return true;
                    }

                    // 8-Handle Resize: works for BOTH root Artboard AND every child element!
                    float newW = m_DragStartSize.x;
                    float newH = m_DragStartSize.y;
                    float newOffL = m_DragStartOffsets.Left;
                    float newOffT = m_DragStartOffsets.Top;
                    const bool isRoot = (sel.get() == m_DocRoot);
                    const bool isCanvasChild = !isRoot && sel->GetParent() && dynamic_cast<UICanvas*>(sel->GetParent()) != nullptr;

                    const bool east  = (m_ActiveHandle == Handle::NE || m_ActiveHandle == Handle::E || m_ActiveHandle == Handle::SE);
                    const bool west  = (m_ActiveHandle == Handle::NW || m_ActiveHandle == Handle::W || m_ActiveHandle == Handle::SW);
                    const bool south = (m_ActiveHandle == Handle::SE || m_ActiveHandle == Handle::S || m_ActiveHandle == Handle::SW);
                    const bool north = (m_ActiveHandle == Handle::NW || m_ActiveHandle == Handle::N || m_ActiveHandle == Handle::NE);

                    const float minDim = isRoot ? 160.0f : 16.0f;
                    if (east)  newW = std::max(minDim, std::round(m_DragStartSize.x + delta.x * (isRoot ? 2.0f : 1.0f)));
                    if (west)
                    {
                        newW = std::max(minDim, std::round(m_DragStartSize.x - delta.x * (isRoot ? 2.0f : 1.0f)));
                        if (isCanvasChild) newOffL = std::round(m_DragStartOffsets.Left + (m_DragStartSize.x - newW));
                    }
                    if (south) newH = std::max(minDim, std::round(m_DragStartSize.y + delta.y * (isRoot ? 2.0f : 1.0f)));
                    if (north)
                    {
                        newH = std::max(minDim, std::round(m_DragStartSize.y - delta.y * (isRoot ? 2.0f : 1.0f)));
                        if (isCanvasChild) newOffT = std::round(m_DragStartOffsets.Top + (m_DragStartSize.y - newH));
                    }

                    if (isRoot && m_ArtboardFrame)
                    {
                        m_ArtboardFrame->WidthMode = UISizeMode::Fixed;
                        m_ArtboardFrame->HeightMode = UISizeMode::Fixed;
                        m_ArtboardFrame->FixedSize = { newW, newH };
                        if (m_ArtboardSizePtr) *m_ArtboardSizePtr = { newW, newH };
                    }
                    else
                    {
                        if (east || west)   { sel->WidthMode = UISizeMode::Fixed;  sel->FixedSize.x = newW; }
                        if (north || south) { sel->HeightMode = UISizeMode::Fixed; sel->FixedSize.y = newH; }
                        if (isCanvasChild)  { sel->AnchorOffsets.Left = newOffL; sel->AnchorOffsets.Top = newOffT; }
                    }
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

                // 1. Check 8 resize handles for ANY selected element (root Artboard OR child!)
                if (m_SelectedPtr)
                {
                    if (Ref<UIElement> sel = m_SelectedPtr->Lock())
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
                            m_DragStartMargin = sel->Margin;
                            return true;
                        }
                    }
                }

                if (!m_DocRoot) return false;
                UIElement* hit = FindDeepestEditableAt(m_DocRoot, ScreenToLayout(e.Position));
                if (!hit) hit = m_DocRoot;
                if (m_OnSelect) m_OnSelect(hit);

                if (hit && hit != m_DocRoot)
                {
                    if (m_OnBeforeMutate) m_OnBeforeMutate();
                    m_ActiveHandle = Handle::Move;
                    m_DragStartMouse = e.Position;
                    m_DragStartSize = hit->GetBounds().Size();
                    m_DragStartOffsets = hit->AnchorOffsets;
                    m_DragStartMargin = hit->Margin;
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

                // Highlight drop target when dragging an element from Add Element
                if (const UIContext* ctx = UIContext::GetCurrent();
                    ctx && ctx->IsDragging() && ctx->GetDragPayload().Type == "ADD_ELEMENT" && stageB.Contains(ctx->GetLastMousePos()))
                {
                    dl.AddRoundedRect({ stageB.Min.x + 2.0f, stageB.Min.y + 2.0f }, { stageB.Max.x - 2.0f, stageB.Max.y - 2.0f },
                        { accent.r, accent.g, accent.b, 0.06f }, glm::vec4(4.0f), 2.0f, accent);
                }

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

                // Noesis-style Grid Track Guide Adorners when a UIGrid (or its child) is selected
                const UIGrid* grid = dynamic_cast<const UIGrid*>(sel.get());
                if (!grid && sel->GetParent())
                    grid = dynamic_cast<const UIGrid*>(sel->GetParent());
                if (grid && !grid->ColumnDefs.empty())
                {
                    const UIRect gb = LayoutToScreen(grid->GetBounds());
                    const float innerW = std::max(1.0f, gb.Width() - grid->Padding.Horizontal());
                    const float colCount = static_cast<float>(grid->ColumnDefs.size());
                    const float stepW = innerW / colCount;
                    for (size_t c = 0; c < grid->ColumnDefs.size(); ++c)
                    {
                        const float x0 = gb.Min.x + grid->Padding.Left + static_cast<float>(c) * stepW;
                        if (c > 0)
                            IconLine(dl, { x0, gb.Min.y }, { x0, gb.Max.y }, { accent.r, accent.g, accent.b, 0.35f }, 1.0f);
                        const auto& def = grid->ColumnDefs[c];
                        std::string badge = (def.Type == UIGridLength::Unit::Auto) ? "Auto"
                                          : (def.Type == UIGridLength::Unit::Pixel ? std::to_string(static_cast<int>(def.Value)) + "px"
                                                                                   : std::to_string(static_cast<int>(def.Value)) + "*");
                        const UIVec2 bsz = UILabel::MeasureText(badge, nullptr, 10.5f);
                        const float bx = x0 + stepW * 0.5f - bsz.x * 0.5f - 4.0f;
                        const float by = gb.Min.y - 16.0f;
                        dl.AddRoundedRect({ bx, by }, { bx + bsz.x + 8.0f, by + 14.0f }, { 0.92f, 0.94f, 0.98f, 0.92f }, glm::vec4(2.5f));
                        dl.AddText(badge, nullptr, { bx + 4.0f, by + 1.0f }, 10.5f, { 0.12f, 0.14f, 0.20f, 1.0f });
                    }
                }

                // Noesis-style Margin Callout Pills (16) on non-zero margins
                auto drawMarginCallout = [&](UIVec2 a, UIVec2 b, float val)
                {
                    if (val < 1.0f) return;
                    IconLine(dl, a, b, { accent.r, accent.g, accent.b, 0.75f }, 1.0f);
                    const std::string txt = std::to_string(static_cast<int>(std::round(val)));
                    const UIVec2 tsz = UILabel::MeasureText(txt, nullptr, 10.5f);
                    const UIVec2 mid = (a + b) * 0.5f;
                    const float pw = tsz.x + 8.0f, ph = 15.0f;
                    dl.AddRoundedRect({ mid.x - pw * 0.5f, mid.y - ph * 0.5f }, { mid.x + pw * 0.5f, mid.y + ph * 0.5f },
                        { 0.94f, 0.95f, 0.98f, 0.95f }, glm::vec4(2.5f), 1.0f, accent);
                    dl.AddText(txt, nullptr, { mid.x - tsz.x * 0.5f, mid.y - tsz.y * 0.5f }, 10.5f, { 0.10f, 0.12f, 0.16f, 1.0f });
                };
                const UIVec2 sc = sb.Center();
                if (sel->Margin.Left > 0.5f)   drawMarginCallout({ sb.Min.x - sel->Margin.Left, sc.y }, { sb.Min.x, sc.y }, sel->Margin.Left);
                if (sel->Margin.Right > 0.5f)  drawMarginCallout({ sb.Max.x, sc.y }, { sb.Max.x + sel->Margin.Right, sc.y }, sel->Margin.Right);
                if (sel->Margin.Top > 0.5f)    drawMarginCallout({ sc.x, sb.Min.y - sel->Margin.Top }, { sc.x, sb.Min.y }, sel->Margin.Top);
                if (sel->Margin.Bottom > 0.5f) drawMarginCallout({ sc.x, sb.Max.y }, { sc.x, sb.Max.y + sel->Margin.Bottom }, sel->Margin.Bottom);

                // Crisp selection outline + ALL 8 white square resize handles (for BOTH root artboard AND children!)
                IconRect(dl, sb.Min, sb.Max, { 0, 0, 0, 0 }, 1.5f, accent);
                for (const UIVec2& pt : GetHandlePositions(sb))
                {
                    IconRect(dl, { pt.x - 4.0f, pt.y - 4.0f }, { pt.x + 4.0f, pt.y + 4.0f },
                        { 1.0f, 1.0f, 1.0f, 1.0f }, 1.5f, accent);
                }

                // Clamped selection pill
                const std::string_view tag = UIRegistry::Get().GetTagName(*sel);
                std::string pill = std::string(tag);
                if (!sel->Name.empty()) pill += "  #" + sel->Name;
                pill += "  " + std::to_string(static_cast<int>(std::round(sel->GetBounds().Width()))) + "x" +
                        std::to_string(static_cast<int>(std::round(sel->GetBounds().Height())));

                constexpr float fs = 14.0f;
                const UIVec2 tsz = UILabel::MeasureText(pill, nullptr, fs);
                const float pw = tsz.x + 14.0f;
                const float ph = tsz.y + 6.0f;
                float px = std::clamp(sb.Min.x, stageB.Min.x + 6.0f, std::max(stageB.Min.x + 6.0f, stageB.Max.x - pw - 6.0f));
                float py = sb.Min.y - ph - 6.0f;
                if (py < stageB.Min.y + 4.0f) py = sb.Min.y + 6.0f;

                dl.AddRoundedRect({ px, py }, { px + pw, py + ph }, accent, glm::vec4(3.0f));
                dl.AddText(pill, nullptr, { px + 7.0f, py + 3.0f }, fs, { 1.0f, 1.0f, 1.0f, 1.0f });
            }

            void HashState(UIStateHasher& h) const override
            {
                UIElement::HashState(h);
                const UIVec2 pan = m_PanPtr ? *m_PanPtr : UIVec2(0.0f);
                const float zoom = m_ZoomPtr ? *m_ZoomPtr : 1.0f;
                const UIRect ab = m_ArtboardFrame ? m_ArtboardFrame->GetBounds() : UIRect{};
                h(static_cast<int8_t>(m_ActiveHandle), m_SnapX, m_SnapY, pan.x, pan.y, zoom,
                  ab.Min.x, ab.Min.y, ab.Max.x, ab.Max.y);
                if (Ref<UIElement> s = m_SelectedPtr ? m_SelectedPtr->Lock() : nullptr)
                    h(s->GetId(), s->GetBounds().Min.x, s->GetBounds().Min.y, s->GetBounds().Max.x, s->GetBounds().Max.y,
                      s->Margin.Left, s->Margin.Top, s->Margin.Right, s->Margin.Bottom);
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
                    if (std::abs(p.x - pts[i].x) <= 7.5f && std::abs(p.y - pts[i].y) <= 7.5f)
                        return static_cast<Handle>(i);
                }
                return Handle::None;
            }

            UIElement* m_DocRoot = nullptr;
            UIElement* m_ArtboardFrame = nullptr;
            UIVec2* m_ArtboardSizePtr = nullptr;
            WeakRef<UIElement>* m_SelectedPtr = nullptr;
            UIVec2* m_PanPtr = nullptr;
            float* m_ZoomPtr = nullptr;
            WeakRef<UIElement> m_Hovered;
            std::function<void(UIElement*)> m_OnSelect;
            std::function<void()> m_OnBeforeMutate;
            std::function<void()> m_OnAfterMutate;
            std::function<void()> m_OnZoomChanged;
            std::function<void(const std::string&, UIElement*, UIVec2)> m_OnDropAdd;

            Handle m_ActiveHandle = Handle::None;
            UIVec2 m_DragStartMouse{ 0.0f };
            UIVec2 m_DragStartSize{ 0.0f };
            UIVec2 m_DragStartPan{ 0.0f };
            UIThickness m_DragStartOffsets{};
            UIThickness m_DragStartMargin{};
            float m_SnapX = -1.0f;
            float m_SnapY = -1.0f;
        };

        constexpr const char* kTemplates[] = {
            // 0: 1:1 Hytale In-Game HUD (Real Zone 1 Emerald Grove world art + authentic top compass + quest tracker + bottom-center vitals & 9-slot pixel-art hotbar)
            R"NUI(
<Canvas Name="HytaleHUD" Bg="#0E1722" ClipChildren="true">
    <!-- Full-bleed Hytale Zone 1 Emerald Grove world backdrop -->
    <Image Name="WorldBackdrop" Src="assets/templates/hytale_world.jpg" Anchor="FullRect" Stretch="UniformToFill" />
    <Box Name="TopReadability" Anchor="TopWide" Height="96" Bg="#080D1466" BgBottom="#080D1400" />
    <Box Name="BottomReadability" Anchor="BottomWide" Height="130" Bg="#080D1400" BgBottom="#070B12B8" />

    <!-- Minimal crisp center aiming reticle -->
    <Box Name="ReticleH" Anchor="Center" Width="12" Height="2" Radius="1" Bg="#FFFFFFE0" ShadowColor="#000000CC" ShadowBlur="3" />
    <Box Name="ReticleV" Anchor="Center" Width="2" Height="12" Radius="1" Bg="#FFFFFFE0" ShadowColor="#000000CC" ShadowBlur="3" />

    <!-- Top-Center Authentic Hytale Compass Ribbon -->
    <VStack Name="Header" Anchor="TopCenter" AnchorOffsets="0, 12, 0, 0" Width="288" Padding="12, 6" Spacing="3" Bg="#11161FD4" BgBottom="#0B0F17DF" BorderColor="#A88B54A6" BorderThickness="1.2" Radius="4" ShadowColor="#00000099" ShadowBlur="14" ShadowOffset="0, 4">
        <HStack Spacing="10" HAlign="Center">
            <Label Text="W" Font="SemiBold" FontSize="13.5" TextColor="#8C9DB2" VAlign="Center" />
            <Label Text="NW" Font="SemiBold" FontSize="13" TextColor="#B3C2D4" VAlign="Center" />
            <HStack Padding="7, 2" Spacing="4" Bg="#B8954836" BorderColor="#F2CE72" BorderThickness="1" Radius="3" VAlign="Center">
                <Label Text="N" Font="Bold" FontSize="14" TextColor="#FFF6D6" ShadowColor="#000000D0" ShadowOffset="0, 1" VAlign="Center" />
            </HStack>
            <Label Text="NE" Font="SemiBold" FontSize="13" TextColor="#B3C2D4" VAlign="Center" />
            <Label Text="E" Font="SemiBold" FontSize="13.5" TextColor="#8C9DB2" VAlign="Center" />
            <HStack Padding="5, 2" Spacing="4" Bg="#3B2B10D0" BorderColor="#E6B84C" BorderThickness="1" Radius="3" VAlign="Center">
                <Path Data="M 12 3 L 20 12 L 12 21 L 4 12 Z" ViewBox="0, 0, 24, 24" Size="11" Stroke="#FACC15" StrokeWidth="2.4" VAlign="Center" />
                <Label Text="142m" Font="Bold" FontSize="12" TextColor="#FDE68A" VAlign="Center" />
            </HStack>
        </HStack>
        <Label Name="Title" Text="{Binding ScreenTitle}" Font="Fantasy" FontSize="12.5" HAlign="Center" TextColor="#F0D89C" ShadowColor="#000000E6" ShadowOffset="0, 1" />
    </VStack>

    <!-- Top-Right Compact Medieval Quest Tracker -->
    <VStack Name="QuestTracker" Anchor="TopRight" AnchorOffsets="0, 12, 14, 0" Width="198" Padding="11, 8" Spacing="6" Bg="#11161FD8" BgBottom="#0A0E16E6" BorderColor="#9A7E49B8" BorderThickness="1.2" Radius="5" ShadowColor="#000000A6" ShadowBlur="16" ShadowOffset="0, 5">
        <HStack Spacing="6">
            <Label Text="OBJECTIVE" Font="Bold" FontSize="11.5" TextColor="#E6C270" VAlign="Center" />
            <Spacer />
            <Badge Name="LevelBadge" Text="{Binding Level}" Font="Bold" Color="#C9963A" TextColor="#FFF6D9" FontSize="11" />
        </HStack>
        <Label Text="Whispering Ruins" Font="Fantasy" FontSize="15.5" TextColor="#FFF9EB" ShadowColor="#000000E0" ShadowOffset="0, 1" />
        <Box Height="1" Bg="#B8954860" />
        <HStack Spacing="7">
            <Path Data="M 4 12 L 10 18 L 20 6" ViewBox="0, 0, 24, 24" Size="13" Stroke="#34D399" StrokeWidth="2.8" VAlign="Center" />
            <Label Text="Cross Sunken Gate" Font="SemiBold" FontSize="12.5" TextColor="#90A4B8" VAlign="Center" />
        </HStack>
        <HStack Spacing="7">
            <Path Data="M 12 4 L 20 12 L 12 20 L 4 12 Z" ViewBox="0, 0, 24, 24" Size="12" Stroke="#F5C451" StrokeWidth="2.4" VAlign="Center" />
            <Label Text="Defeat Trork Chief" Font="SemiBold" FontSize="12.5" TextColor="#F4F7FA" ShadowColor="#000000CC" ShadowOffset="0, 1" VAlign="Center" />
        </HStack>
    </VStack>

    <!-- Bottom-Center Authentic Hytale Vitals (directly above Hotbar) + 9-Slot Carved Hotbar -->
    <VStack Name="HotbarCluster" Anchor="BottomCenter" AnchorOffsets="0, 0, 0, 12" Spacing="7">
        <!-- Health & Stamina Bars Spanning Above the Hotbar -->
        <HStack Name="VitalCard" Width="542" Spacing="10" HAlign="Center">
            <HStack Width="Fill" Padding="6, 3" Spacing="7" Bg="#141820DC" BorderColor="#7D643AB0" BorderThickness="1.2" Radius="4" ShadowColor="#000000A0" ShadowBlur="10">
                <Icon Glyph="Heart" Size="16" Color="#F04458" VAlign="Center" />
                <ProgressBar Name="HpBar" Progress="{Binding Health}" Height="20" Bg="#1A0C10" BorderColor="#61222C" BorderThickness="1" Radius="3" FillColor="#EA3B4F" FillBottom="#9B1528" Text="{Binding HealthText}" Font="Bold" FontSize="12.5" TextColor="#FFFFFF" ShadowColor="#000000E0" ShadowOffset="0, 1" />
            </HStack>
            <HStack Width="Fill" Padding="6, 3" Spacing="7" Bg="#141820DC" BorderColor="#7D643AB0" BorderThickness="1.2" Radius="4" ShadowColor="#000000A0" ShadowBlur="10">
                <Icon Glyph="Bolt" Size="16" Color="#F5B82E" VAlign="Center" />
                <ProgressBar Name="StaminaBar" Progress="{Binding Stamina}" Height="20" Bg="#19140A" BorderColor="#664B1C" BorderThickness="1" Radius="3" FillColor="#F2B830" FillBottom="#AD6E10" Text="{Binding StaminaText}" Font="Bold" FontSize="12.5" TextColor="#FFFDF5" ShadowColor="#000000E0" ShadowOffset="0, 1" />
            </HStack>
        </HStack>

        <!-- 9-Slot Hytale Hotbar with Real Pixel-Art RPG Item Textures & Durability -->
        <VStack Name="HotbarDock" Padding="7, 6" Spacing="5" Bg="#11161FE0" BgBottom="#0A0E15EB" BorderColor="#78623CA6" BorderThickness="1.5" Radius="6" ShadowColor="#000000CC" ShadowBlur="18" ShadowOffset="0, 5">
            <HStack Name="ActionBar" Spacing="5">
                <Overlay Name="Slot1" Width="54" Height="54" Bg="#2C2314EB" BgBottom="#17120AF2" BorderColor="#F6CC5B" BorderThickness="2.2" Radius="4" ShadowColor="#F6CC5B88" ShadowBlur="12">
                    <Image Src="assets/templates/item_sword.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="1" Font="Bold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#FFE69E" ShadowColor="#000000E0" ShadowOffset="0, 1" />
                    <Box Height="3" Width="40" HAlign="Center" VAlign="End" Margin="0, 0, 0, 3" Radius="1" Bg="#4ADE80" />
                </Overlay>
                <Overlay Name="Slot2" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_bow.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="2" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Box Height="3" Width="32" HAlign="Start" VAlign="End" Margin="6, 0, 0, 3" Radius="1" Bg="#4ADE80" />
                </Overlay>
                <Overlay Name="Slot3" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_pickaxe.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="3" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Box Height="3" Width="26" HAlign="Start" VAlign="End" Margin="6, 0, 0, 3" Radius="1" Bg="#FACC15" />
                </Overlay>
                <Overlay Name="Slot4" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_staff.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="4" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                </Overlay>
                <Overlay Name="Slot5" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_shield.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="5" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                </Overlay>
                <Overlay Name="Slot6" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_potion.png" Width="34" Height="34" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="6" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Label Text="4" Font="Bold" FontSize="12" HAlign="End" VAlign="End" Margin="0, 0, 4, 2" TextColor="#FFFFFF" ShadowColor="#000000F0" ShadowOffset="1, 1" />
                </Overlay>
                <Overlay Name="Slot7" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_food.png" Width="34" Height="34" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="7" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Label Text="8" Font="Bold" FontSize="12" HAlign="End" VAlign="End" Margin="0, 0, 4, 2" TextColor="#FFFFFF" ShadowColor="#000000F0" ShadowOffset="1, 1" />
                </Overlay>
                <Overlay Name="Slot8" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_torch.png" Width="34" Height="34" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="8" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Label Text="24" Font="Bold" FontSize="12" HAlign="End" VAlign="End" Margin="0, 0, 4, 2" TextColor="#FFFFFF" ShadowColor="#000000F0" ShadowOffset="1, 1" />
                </Overlay>
                <Overlay Name="Slot9" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/mc_grass.png" Width="32" Height="32" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="9" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Label Text="64" Font="Bold" FontSize="12" HAlign="End" VAlign="End" Margin="0, 0, 4, 2" TextColor="#FFFFFF" ShadowColor="#000000F0" ShadowOffset="1, 1" />
                </Overlay>
            </HStack>
            <ProgressBar Name="ManaBar" Progress="{Binding Mana}" Height="6" Bg="#0B131E" BorderColor="#2A445E" BorderThickness="1" Radius="3" FillColor="#38BDF8" FillBottom="#0284C7" ShowPercent="false" />
        </VStack>
    </VStack>
</Canvas>
)NUI",
            // 1: 1:1 Official Minecraft: Java Edition PC Launcher (Dark sidebar + top Play/Installations/Realms/Skins tabs + Hero Key Art + Protruding 3D Emerald PLAY button)
            R"NUI(
<DockPanel Name="MinecraftLauncher" Bg="#1D1E1E" Spacing="0" Padding="0">
    <!-- Authentic Left Navigation Sidebar (#1D1E1E) -->
    <VStack Name="LauncherSidebar" Dock="Left" Width="184" Bg="#1D1E1E" BorderColor="#101112" BorderThickness="1" Padding="0, 10, 0, 8" Spacing="2">
        <!-- Account Profile Header -->
        <HStack Padding="12, 6" Spacing="9">
            <Image Src="assets/templates/mc_steve.png" Width="28" Height="28" Stretch="Fill" Radius="2" VAlign="Center" />
            <VStack Spacing="0" VAlign="Center">
                <Label Name="AccountName" Text="{Binding AccountName}" Font="Bold" FontSize="13.5" TextColor="#FFFFFF" />
                <Label Text="Microsoft account" Font="Regular" FontSize="11.5" TextColor="#9BA0A6" />
            </VStack>
        </HStack>
        <Box Height="1" Bg="#2E3033" Margin="0, 5, 0, 5" />

        <!-- News / Home -->
        <HStack Padding="14, 7" Spacing="10">
            <Path Data="M 4 5 H 20 V 19 H 4 Z M 7 9 H 17 M 7 13 H 14" ViewBox="0, 0, 24, 24" Size="18" Stroke="#B8BDC4" StrokeWidth="1.8" VAlign="Center" />
            <Label Text="News" Font="SemiBold" FontSize="13.5" TextColor="#D0D4DA" VAlign="Center" />
        </HStack>

        <!-- ACTIVE: Minecraft: Java Edition (bright green left accent strip) -->
        <HStack Padding="0, 0, 10, 0" Spacing="0" Bg="#2B2D2F">
            <Box Width="4" Height="46" Bg="#00A854" />
            <HStack Padding="10, 7" Spacing="10" Width="Fill">
                <Image Src="assets/templates/mc_grass.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
                <VStack Spacing="0" VAlign="Center">
                    <Label Text="MINECRAFT:" Font="Bold" FontSize="10.5" TextColor="#D8DCE0" />
                    <Label Text="Java Edition" Font="Bold" FontSize="13.5" TextColor="#FFFFFF" />
                </VStack>
            </HStack>
        </HStack>

        <!-- Minecraft for Windows -->
        <HStack Padding="14, 7" Spacing="10">
            <Image Src="assets/templates/mc_bedrock.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
            <VStack Spacing="0" VAlign="Center">
                <Label Text="MINECRAFT" Font="SemiBold" FontSize="10.5" TextColor="#9DA2A8" />
                <Label Text="for Windows" Font="SemiBold" FontSize="13" TextColor="#C5C9CF" />
            </VStack>
        </HStack>

        <!-- Minecraft Dungeons -->
        <HStack Padding="14, 7" Spacing="10">
            <Image Src="assets/templates/mc_dungeons.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
            <VStack Spacing="0" VAlign="Center">
                <Label Text="MINECRAFT" Font="SemiBold" FontSize="10.5" TextColor="#9DA2A8" />
                <Label Text="Dungeons" Font="SemiBold" FontSize="13" TextColor="#C5C9CF" />
            </VStack>
        </HStack>

        <!-- Minecraft Legends -->
        <HStack Padding="14, 7" Spacing="10">
            <Image Src="assets/templates/mc_legends.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
            <VStack Spacing="0" VAlign="Center">
                <Label Text="MINECRAFT" Font="SemiBold" FontSize="10.5" TextColor="#9DA2A8" />
                <Label Text="Legends" Font="SemiBold" FontSize="13" TextColor="#C5C9CF" />
            </VStack>
        </HStack>

        <Spacer />
        <Box Height="1" Bg="#2E3033" Margin="0, 4, 0, 4" />
        <HStack Padding="14, 6" Spacing="10">
            <Path Data="M 12 8 L 15 9 L 16 12 L 15 15 L 12 16 L 9 15 L 8 12 L 9 9 Z M 12 3 V 6 M 12 18 V 21 M 3 12 H 6 M 18 12 H 21 M 6 6 L 8 8 M 16 16 L 18 18 M 18 6 L 16 8 M 8 16 L 6 18" ViewBox="0, 0, 24, 24" Size="18" Stroke="#B8BDC4" StrokeWidth="1.9" VAlign="Center" />
            <Label Text="Settings" Font="SemiBold" FontSize="13.5" TextColor="#D0D4DA" VAlign="Center" />
        </HStack>
    </VStack>

    <!-- Main Content Column -->
    <DockPanel Spacing="0" Padding="0">
        <!-- Top Game Title + Sub-Tabs Bar (#262626) -->
        <VStack Name="TopNavBar" Dock="Top" Bg="#262626" BorderColor="#141516" BorderThickness="1" Padding="18, 9, 18, 0" Spacing="5">
            <Label Text="MINECRAFT: JAVA EDITION" Font="Bold" FontSize="12.5" TextColor="#FFFFFF" />
            <HStack Spacing="20">
                <VStack Spacing="5">
                    <Label Text="Play" Font="Bold" FontSize="14.5" TextColor="#FFFFFF" />
                    <Box Height="3" Bg="#00A854" />
                </VStack>
                <Label Text="Installations" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" VAlign="Start" />
                <Label Text="Realms" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" VAlign="Start" />
                <Label Text="Skins" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" VAlign="Start" />
                <Label Text="Patch Notes" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" VAlign="Start" />
            </HStack>
        </VStack>

        <!-- Hero Key Art Stage + Authentic Bottom Launch Bar + Protruding Emerald PLAY Button -->
        <Canvas Name="HeroStage" ClipChildren="true">
            <Image Name="HeroArt" Src="assets/templates/minecraft_keyart.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Box Name="HeroTopShade" Anchor="TopWide" Height="88" Bg="#00000044" BgBottom="#00000000" />
            <Box Name="HeroBotShade" Anchor="BottomWide" Height="150" Bg="#00000000" BgBottom="#000000B0" />

            <!-- Iconic Centered Pixel-Block MINECRAFT: JAVA EDITION Logo -->
            <VStack Name="TitleBanner" Anchor="TopCenter" AnchorOffsets="0, 26, 0, 0" Spacing="4">
                <Label Name="LogoTitle" Text="MINECRAFT" Font="Pixel" FontSize="38" HAlign="Center" TextColor="#F4F6F9" ShadowColor="#121418F5" ShadowOffset="3, 5" />
                <HStack HAlign="Center" Padding="10, 3" Bg="#1A1C20E6" BorderColor="#68707A" BorderThickness="1.5" Radius="2" ShadowColor="#000000B0" ShadowBlur="10">
                    <Label Text="JAVA EDITION" Font="Pixel" FontSize="12" TextColor="#F3F5F8" ShadowColor="#000000D0" ShadowOffset="1, 2" />
                </HStack>
            </VStack>

            <!-- Dark Launcher Bottom Bar (#1D1E1E) -->
            <HStack Name="LaunchBar" Anchor="BottomWide" Height="64" Bg="#1D1E1EF8" BorderColor="#303236" BorderThickness="1" Padding="16, 0" Spacing="10">
                <HStack Spacing="9" VAlign="Center">
                    <Image Src="assets/templates/mc_grass.png" Width="28" Height="28" Stretch="Fill" VAlign="Center" />
                    <VStack Spacing="0" VAlign="Center">
                        <Label Name="VersionName" Text="{Binding VersionName}" Font="Bold" FontSize="14" TextColor="#FFFFFF" />
                        <Label Name="VersionNumber" Text="{Binding VersionNumber}" Font="Regular" FontSize="12.5" TextColor="#A9AEB5" />
                    </VStack>
                </HStack>
                <Spacer />
                <Label Name="FooterPlayer" Text="{Binding AccountName}" Font="SemiBold" FontSize="13.5" TextColor="#C5C9CF" VAlign="Center" />
            </HStack>

            <!-- Iconic Raised 3D-Beveled Emerald Green PLAY Button (Protruding Above Launch Bar!) -->
            <VStack Name="PlayBtnFrame" Anchor="BottomCenter" AnchorOffsets="0, 0, 0, 14" Padding="2" Spacing="0" Bg="#090A0B" Radius="2" ShadowColor="#000000CC" ShadowBlur="20" ShadowOffset="0, 6">
                <Box Height="3" Bg="#3AE86B" />
                <Button Name="PlayBtn" Text="PLAY" Width="196" Height="48" Font="Pixel" FontSize="22" Bg="#008542" BgBottom="#007339" BorderColor="#008542" BorderThickness="0" Radius="0" TextColor="#FFFFFF" />
                <Box Height="4" Bg="#004D26" />
            </VStack>
        </Canvas>
    </DockPanel>
</DockPanel>
)NUI",
            // 2: 1:1 Noesis Studio "Ombras" Dark Fantasy Character Select (Proving exact parity with Noesis Studio's showcase!)
            R"NUI(
<Canvas Name="OmbrasScreen" Bg="#0C1117" ClipChildren="true">
    <Image Name="CathedralBackdrop" Src="assets/templates/fantasy_backdrop.jpg" Anchor="FullRect" Stretch="UniformToFill" />
    <Box Anchor="FullRect" Bg="#090F1748" BgBottom="#070B10A8" />

    <!-- Top Sculpted Title + Divider Line -->
    <VStack Name="Header" Anchor="TopWide" AnchorOffsets="24, 16, 24, 0" Spacing="8">
        <HStack>
            <Label Name="Title" Text="{Binding ScreenTitle}" Font="Fantasy" FontSize="26" TextColor="#C4CCD8" ShadowColor="#000000D0" ShadowOffset="0, 2" VAlign="Center" />
            <Spacer />
            <HStack Spacing="8" VAlign="Center">
                <Label Name="UserHandle" Text="{Binding Username}" Font="SemiBold" FontSize="14.5" TextColor="#98A5B5" VAlign="Center" />
                <Path Data="M 12 2 L 21 12 L 12 22 L 3 12 Z M 12 6 L 17 12 L 12 18 L 7 12 Z" ViewBox="0, 0, 24, 24" Size="18" Stroke="#98A5B5" StrokeWidth="1.6" VAlign="Center" />
            </HStack>
        </HStack>
        <Box Height="1" Bg="#8DA0B844" />
    </VStack>

    <!-- 4 Atmospheric Vertical Portrait Cards -->
    <HStack Name="CardGallery" Anchor="Center" AnchorOffsets="0, 8, 0, 0" Spacing="14">
        <!-- Card 01: Selected with subtle silver-blue Noesis rim glow -->
        <Overlay Name="Card1" Width="156" Height="286" Bg="#101822" BorderColor="#9AB4D4" BorderThickness="1.5" Radius="3" ShadowColor="#7AA6D64D" ShadowBlur="18" ClipChildren="true">
            <Image Src="assets/templates/ombras_1.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Box VAlign="End" Height="108" Bg="#0A101800" BgBottom="#080D14F2" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5">
                <Label Text="despair" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#E6EDF7" ShadowColor="#000000EE" ShadowOffset="0, 2" />
                <Box Height="1" Bg="#9AB4D466" />
                <Label Text="01" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#90A4BC" />
            </VStack>
        </Overlay>
        <!-- Card 02 -->
        <Overlay Name="Card2" Width="156" Height="286" Bg="#101822" BorderColor="#3A4A5C99" BorderThickness="1" Radius="3" ClipChildren="true">
            <Image Src="assets/templates/ombras_2.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Box VAlign="End" Height="108" Bg="#0A101800" BgBottom="#080D14F2" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5">
                <Label Text="fear" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#B6C2D2" ShadowColor="#000000EE" ShadowOffset="0, 2" />
                <Box Height="1" Bg="#64788E44" />
                <Label Text="02" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#6F8096" />
            </VStack>
        </Overlay>
        <!-- Card 03 -->
        <Overlay Name="Card3" Width="156" Height="286" Bg="#101822" BorderColor="#3A4A5C99" BorderThickness="1" Radius="3" ClipChildren="true">
            <Image Src="assets/templates/ombras_3.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Box VAlign="End" Height="108" Bg="#0A101800" BgBottom="#080D14F2" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5">
                <Label Text="regret" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#B6C2D2" ShadowColor="#000000EE" ShadowOffset="0, 2" />
                <Box Height="1" Bg="#64788E44" />
                <Label Text="03" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#6F8096" />
            </VStack>
        </Overlay>
        <!-- Card 04 -->
        <Overlay Name="Card4" Width="156" Height="286" Bg="#101822" BorderColor="#3A4A5C99" BorderThickness="1" Radius="3" ClipChildren="true">
            <Image Src="assets/templates/ombras_4.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Box VAlign="End" Height="108" Bg="#0A101800" BgBottom="#080D14F2" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5">
                <Label Text="greed" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#B6C2D2" ShadowColor="#000000EE" ShadowOffset="0, 2" />
                <Box Height="1" Bg="#64788E44" />
                <Label Text="04" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#6F8096" />
            </VStack>
        </Overlay>
    </HStack>

    <!-- Bottom Action Strip -->
    <HStack Name="FooterBar" Anchor="BottomWide" AnchorOffsets="24, 0, 24, 16">
        <VStack Spacing="1" VAlign="Center">
            <Label Name="SelectedClass" Text="{Binding SelectedClass}" Font="Fantasy" FontSize="14.5" TextColor="#DCE5F2" />
            <Label Text="Order of the Eclipse  |  Sanctum Awaits" Font="Regular" FontSize="12.5" TextColor="#8999AD" />
        </VStack>
        <Spacer />
        <Button Name="EnterBtn" Text="ENTER SANCTUM" Font="Fantasy" FontSize="14" Height="36" Bg="#1C2736E6" BgBottom="#111924F2" BorderColor="#9AB4D4" BorderThickness="1.2" Radius="3" TextColor="#EDF3FA" ShadowColor="#7AA6D644" ShadowBlur="12" VAlign="Center" />
    </HStack>
</Canvas>
)NUI",
            // 3: Modern AAA Sci-Fi / Tactical Game Settings Menu (with Bold/SemiBold Typography & SVG Paths)
            R"NUI(
<DockPanel Name="SettingsScreen" Bg="#0A0F18" BgBottom="#121C2D" Padding="14" Spacing="12">
    <HStack Name="Header" Dock="Top" Padding="14, 10" Spacing="10" Bg="#131D2DF0" BgBottom="#0E1622F5" BorderColor="#273B57" BorderThickness="1.2" Radius="8" ShadowColor="#00000099" ShadowBlur="16" ShadowOffset="0, 4">
        <Box Width="4" Height="24" Radius="2" Bg="#22D3EE" ShadowColor="#22D3EE99" ShadowBlur="8" VAlign="Center" />
        <Label Name="Title" Text="{Binding ScreenTitle}" Font="Bold" FontSize="18.5" TextColor="#F4F8FF" ShadowColor="#000000AA" ShadowOffset="0, 1" VAlign="Center" />
        <Badge Name="VersionBadge" Text="{Binding Version}" Font="Bold" Color="#22D3EE" TextColor="#CFFAFE" FontSize="11.5" VAlign="Center" />
        <Spacer />
        <HStack Padding="9, 4" Spacing="6" Bg="#0B1320" BorderColor="#1D384F" BorderThickness="1" Radius="5" VAlign="Center">
            <Box Width="7" Height="7" Radius="3.5" Bg="#34D399" ShadowColor="#34D399CC" ShadowBlur="6" VAlign="Center" />
            <Label Text="144 FPS  |  6.8ms" Font="SemiBold" FontSize="12.5" TextColor="#6EE7B7" VAlign="Center" />
        </HStack>
        <Button Name="ApplyBtn" Text="APPLY CHANGES" Font="Bold" Bg="#0EA5E9" BgBottom="#0369A1" BorderColor="#67E8F9" BorderThickness="1.2" Radius="5" FontSize="13" TextColor="#FFFFFF" ShadowColor="#0EA5E966" ShadowBlur="10" VAlign="Center" />
    </HStack>

    <VStack Name="CategoryRail" Dock="Left" Width="162" Padding="9" Spacing="6" Bg="#0F1725EB" BgBottom="#0B111DF2" BorderColor="#23344D" BorderThickness="1" Radius="8">
        <Label Text="CATEGORIES" Font="Bold" FontSize="11.5" TextColor="#7A92AE" Margin="4, 2, 0, 2" />
        <HStack Padding="10, 8" Spacing="8" Bg="#14334C" BgBottom="#0E2438" BorderColor="#22D3EE" BorderThickness="1.5" Radius="6" ShadowColor="#22D3EE33" ShadowBlur="10">
            <Icon Glyph="Monitor" Size="16" Color="#22D3EE" VAlign="Center" />
            <Label Text="GRAPHICS" Font="Bold" FontSize="13.5" TextColor="#E6FBFF" VAlign="Center" />
        </HStack>
        <HStack Padding="10, 8" Spacing="8" Bg="#131C2B" BorderColor="#223147" BorderThickness="1" Radius="6">
            <Icon Glyph="Speaker" Size="16" Color="#88A0BC" VAlign="Center" />
            <Label Text="AUDIO" Font="SemiBold" FontSize="13.5" TextColor="#B3C5DA" VAlign="Center" />
        </HStack>
        <HStack Padding="10, 8" Spacing="8" Bg="#131C2B" BorderColor="#223147" BorderThickness="1" Radius="6">
            <Icon Glyph="Gamepad" Size="16" Color="#88A0BC" VAlign="Center" />
            <Label Text="CONTROLS" Font="SemiBold" FontSize="13.5" TextColor="#B3C5DA" VAlign="Center" />
        </HStack>
        <HStack Padding="10, 8" Spacing="8" Bg="#131C2B" BorderColor="#223147" BorderThickness="1" Radius="6">
            <Icon Glyph="Star" Size="16" Color="#88A0BC" VAlign="Center" />
            <Label Text="INTERFACE" Font="SemiBold" FontSize="13.5" TextColor="#B3C5DA" VAlign="Center" />
        </HStack>
        <Spacer />
        <VStack Padding="9, 8" Spacing="5" Bg="#0B111C" BorderColor="#1D2E42" BorderThickness="1" Radius="6">
            <HStack>
                <Label Text="VRAM" Font="Bold" FontSize="11.5" TextColor="#8AA0BA" />
                <Spacer />
                <Label Text="4.6 / 8 GB" Font="SemiBold" FontSize="11.5" TextColor="#67E8F9" />
            </HStack>
            <ProgressBar Name="VramBar" Progress="0.58" Height="7" Bg="#070C14" BorderColor="#1E344B" BorderThickness="1" Radius="3.5" FillColor="#22D3EE" FillBottom="#0284C7" ShowPercent="false" />
        </VStack>
    </VStack>

    <VStack Name="ControlsGrid" Spacing="10">
        <VStack Padding="14, 10" Spacing="8" Bg="#121B2BEB" BgBottom="#0D1420F2" BorderColor="#23364F" BorderThickness="1" Radius="8" ShadowColor="#00000066" ShadowBlur="12">
            <HStack Spacing="8">
                <Label Text="DISPLAY &amp; RENDERING" Font="Bold" FontSize="12.5" TextColor="#38BDF8" VAlign="Center" />
                <Spacer />
                <Badge Text="ULTRA PRESET" Font="Bold" Color="#A855F7" TextColor="#F3E8FF" FontSize="11" />
            </HStack>
            <Box Height="1" Bg="#23364F88" />
            <Grid Columns="150, *" Gap="9" AutoFlow="true">
                <Label Text="Render Scale" Font="SemiBold" FontSize="14.5" TextColor="#E2ECF7" VAlign="Center" />
                <ProgressBar Name="QualityBar" Progress="{Binding Quality}" Height="23" Bg="#090F18" BorderColor="#263C56" BorderThickness="1" Radius="5" FillColor="#38BDF8" FillBottom="#0284C7" Text="100%  |  2560 x 1440" Font="Bold" TextColor="#FFFFFF" FontSize="12.5" />
                <Label Text="Field of View" Font="SemiBold" FontSize="14.5" TextColor="#E2ECF7" VAlign="Center" />
                <Slider Name="FovSlider" Value="103" Min="70" Max="120" Accent="#22D3EE" Format="{:.0f}" />
                <Label Text="Master Volume" Font="SemiBold" FontSize="14.5" TextColor="#E2ECF7" VAlign="Center" />
                <Slider Name="VolumeSlider" Value="{Binding Volume}" Accent="#34D399" />
            </Grid>
        </VStack>
        <VStack Padding="14, 10" Spacing="8" Bg="#121B2BEB" BgBottom="#0D1420F2" BorderColor="#23364F" BorderThickness="1" Radius="8" ShadowColor="#00000066" ShadowBlur="12">
            <Label Text="POST-PROCESSING &amp; CALLSIGN" Font="Bold" FontSize="12.5" TextColor="#38BDF8" />
            <Box Height="1" Bg="#23364F88" />
            <Grid Columns="150, *" Gap="9" AutoFlow="true">
                <Label Text="Player Callsign" Font="SemiBold" FontSize="14.5" TextColor="#E2ECF7" VAlign="Center" />
                <TextInput Name="PlayerName" Text="{Binding PlayerName}" Placeholder="Enter callsign..." Bg="#090F18" BorderColor="#263C56" Radius="5" TextColor="#F1F5F9" />
                <Label Text="Volumetric Bloom" Font="SemiBold" FontSize="14.5" TextColor="#E2ECF7" VAlign="Center" />
                <ToggleSwitch Name="BloomToggle" Checked="true" OnColor="#22D3EE" Label="High Dynamic Range" Font="SemiBold" TextColor="#D0DEEE" FontSize="14" />
                <Label Text="Low Latency" Font="SemiBold" FontSize="14.5" TextColor="#E2ECF7" VAlign="Center" />
                <ToggleSwitch Name="ReflexToggle" Checked="true" OnColor="#34D399" Label="Reflex + Boost" Font="SemiBold" TextColor="#D0DEEE" FontSize="14" />
            </Grid>
        </VStack>
        <HStack Padding="12, 9" Spacing="8" Bg="#101826EB" BgBottom="#0B111DF2" BorderColor="#23364F" BorderThickness="1" Radius="8">
            <Label Text="QUALITY" Font="Bold" FontSize="12" TextColor="#8AA0BA" VAlign="Center" Margin="2, 0, 4, 0" />
            <Button Text="LOW" Font="SemiBold" Bg="#141E2E" BorderColor="#24354D" Radius="4" FontSize="12.5" TextColor="#A6BBD1" />
            <Button Text="MED" Font="SemiBold" Bg="#141E2E" BorderColor="#24354D" Radius="4" FontSize="12.5" TextColor="#A6BBD1" />
            <Button Text="HIGH" Font="SemiBold" Bg="#141E2E" BorderColor="#24354D" Radius="4" FontSize="12.5" TextColor="#A6BBD1" />
            <Button Text="ULTRA" Font="Bold" Bg="#143652" BgBottom="#0E253A" BorderColor="#22D3EE" BorderThickness="1.5" Radius="4" FontSize="12.5" TextColor="#7CF0FF" ShadowColor="#22D3EE44" ShadowBlur="8" />
            <Spacer />
            <Button Name="ResetBtn" Text="RESET DEFAULTS" Font="Bold" Bg="#1A1520" BorderColor="#543347" Radius="4" FontSize="12.5" TextColor="#FDA4AF" />
        </HStack>
    </VStack>
</DockPanel>
)NUI",
            // 4: Blank Canvas
            R"NUI(<Canvas Name="BlankCanvas" Bg="#141821" />)NUI"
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

    void UIEditorWorkspace::OnUpdate(float dt)
    {
        UIElement::OnUpdate(dt);
        if (m_Storyboard.Playing && m_DocRoot)
        {
            m_Storyboard.Update(dt, [this](const std::string& targetName, UIAnimProp prop, float val)
            {
                if (UIElement* el = UIDataContext::FindByName(m_DocRoot.get(), targetName))
                    ApplyAnimValueToElement(*el, prop, val);
            });
            UpdateTimelineTimeLabel();
            if (!m_Storyboard.Playing && m_AnimPlayBtn)
            {
                m_AnimPlayBtn->Icon = EditorIcon::Play;
                m_AnimPlayBtn->Active = false;
            }
        }

        // Live Hot-Reload watcher (checks .nui file & watched .nstyle theme every 0.5s with zero idle overhead)
        m_HotReloadTimer += dt;
        if (m_HotReloadTimer >= 0.5f)
        {
            m_HotReloadTimer = 0.0f;
            UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
            if (ctx && ctx->GetTheme())
                ctx->GetTheme()->PollHotReload();
            if (m_HasWatchedFile && !m_CurrentPath.empty())
            {
                std::error_code ec;
                if (std::filesystem::exists(m_CurrentPath, ec))
                {
                    const auto t = std::filesystem::last_write_time(m_CurrentPath, ec);
                    if (!ec && t != m_WatchedWriteTime)
                    {
                        m_WatchedWriteTime = t;
                        std::string err;
                        if (Ref<UIElement> reloaded = UIMarkup::LoadUI(m_CurrentPath, &err))
                        {
                            AttachDocument(reloaded);
                            ApplyDataContext();
                            SetStatus("Hot-reloaded '" + m_CurrentPath.filename().string() + "'");
                        }
                    }
                }
            }
        }
    }

    void UIEditorWorkspace::FocusDockPanel(const std::string& title)
    {
        if (!m_DockSpace) return;
        if (!m_DockSpace->HasPanel(title))
        {
            if (title == "Add Element")     m_DockSpace->AddPanel(title, m_AddElementPanel, UIDockDropZone::OuterLeft, "", 0.22f);
            else if (title == "Navigator")  m_DockSpace->AddPanel(title, m_NavigatorPanel,  UIDockDropZone::Bottom, "Add Element", 0.48f);
            else if (title == "Animation")  m_DockSpace->AddPanel(title, m_TimelinePanel,   UIDockDropZone::Bottom, "Viewport", 0.28f);
            else if (title == "XML Code")   m_DockSpace->AddPanel(title, m_CodePanel,       UIDockDropZone::Center, "Viewport", 1.0f);
            else if (title == "Properties") m_DockSpace->AddPanel(title, m_PropertiesPanel, UIDockDropZone::OuterRight, "", 0.25f);
            else if (title == "Data")       m_DockSpace->AddPanel(title, m_DataPanel,       UIDockDropZone::Center, "Properties", 1.0f);
            else if (title == "Resources")  m_DockSpace->AddPanel(title, m_ResourcesPanel,  UIDockDropZone::Center, "Properties", 1.0f);
        }
        if (auto n = m_DockSpace->FindNodeByPanelTitle(title); n && n->TabPanel)
        {
            for (size_t i = 0; i < n->TabPanel->GetTabCount(); ++i)
            {
                if (n->TabPanel->GetTabTitle(i) == title)
                {
                    n->TabPanel->SetActiveTab(i);
                    break;
                }
            }
        }
        if (title == "XML Code") RefreshCodeView();
        SetStatus("Focused " + title + " panel.");
    }

    void UIEditorWorkspace::BuildChrome()
    {
        auto rootDock = MakeUI<UIDockPanel>(true, 0.0f);
        rootDock->WidthMode = UISizeMode::Fill;
        rootDock->HeightMode = UISizeMode::Fill;

        // =====================================================================
        // 1. Sleek 42px Left Activity Rail (ALL HitTestMode::Self clickable!)
        // =====================================================================
        m_ActivityRail = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
        m_ActivityRail->Name = "ActivityRail";
        m_ActivityRail->Dock = UIDock::Left;
        m_ActivityRail->WidthMode = UISizeMode::Fixed;
        m_ActivityRail->FixedSize = { 42.0f, 0.0f };
        m_ActivityRail->StyleClass = "Panel";
        m_ActivityRail->DrawBackground = true;
        m_ActivityRail->Padding = UIThickness::Symmetric(5.0f, 8.0f);

        auto addRailBtn = [&](const char* name, EditorIcon ic, const char* tip, std::function<void()> fn) -> Ref<StudioIconButton>
        {
            auto b = MakeUI<StudioIconButton>(ic, tip, std::move(fn), false, 32.0f);
            b->Name = name;
            b->HAlign = UIAlignment::Center;
            m_ActivityRail->AddChild(b);
            return b;
        };

        addRailBtn("RailAdd",       EditorIcon::Plus,      "Add Element Panel",       [this]() { FocusDockPanel("Add Element"); });
        addRailBtn("RailNavigator", EditorIcon::Layers,    "Navigator Hierarchy",     [this]() { FocusDockPanel("Navigator"); });
        addRailBtn("RailAnimation", EditorIcon::Animation, "Animation Timeline",      [this]() { FocusDockPanel("Animation"); });
        addRailBtn("RailData",      EditorIcon::Data,      "Design-Time Data Panel",  [this]() { FocusDockPanel("Data"); });
        addRailBtn("RailResources", EditorIcon::Resources, "Resources & Styles CSS",  [this]() { FocusDockPanel("Resources"); });
        addRailBtn("RailCode",      EditorIcon::Code,      "XML Code Panel",          [this]() { FocusDockPanel("XML Code"); });

        m_ActivityRail->AddChild(MakeUI<UISpacer>(1.0f));

        addRailBtn("RailSave", EditorIcon::Save, "Save .nui XML (Ctrl+S)", [this]()
        {
            SaveDocument(m_PathInput ? m_PathInput->Text : m_CurrentPath.string());
        });
        addRailBtn("RailCook", EditorIcon::Cook, "Cook .nuib Binary", [this]()
        {
            std::filesystem::path p(m_PathInput ? m_PathInput->Text : m_CurrentPath.string());
            p.replace_extension(".nuib");
            CookDocument(p);
        });
        m_ThemeBtn = addRailBtn("RailTheme", EditorIcon::Sun, "Toggle Dark / Light Theme", [this]() { SetLightTheme(!m_LightTheme); });

        rootDock->AddChild(m_ActivityRail);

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

        m_BreadcrumbLabel = MakeUI<UILabel>("SettingsScreen", 14.0f);
        m_BreadcrumbLabel->VAlign = UIAlignment::Center;
        statusBar->AddChild(m_BreadcrumbLabel);
        statusBar->AddChild(MakeUI<UISpacer>(1.0f));

        m_StatusLabel = MakeUI<UILabel>("Click/Drag Add Element  |  Drag handles to resize  |  Drag tabs to dock/float", 14.0f);
        m_StatusLabel->VAlign = UIAlignment::Center;
        m_StatusLabel->InlineStyle.TextToken = "$TextMuted";
        statusBar->AddChild(m_StatusLabel);
        rootDock->AddChild(statusBar);

        // =====================================================================
        // 3. Real IDE UIDockSpace (all panels movable, dockable, floatable!)
        // =====================================================================
        m_ViewportPanel   = BuildViewportPanel();
        m_CodePanel       = BuildCodePanel();
        m_AddElementPanel = BuildAddElementPanel();
        m_NavigatorPanel  = BuildNavigatorPanel();
        m_TimelinePanel   = BuildTimelinePanel();
        m_PropertiesPanel = BuildPropertiesPanel();
        m_DataPanel       = BuildDataPanel();
        m_ResourcesPanel  = BuildResourcesPanel();

        m_DockSpace = MakeUI<UIDockSpace>();
        m_DockSpace->SetContext(m_Context);
        m_DockSpace->WidthMode = UISizeMode::Fill;
        m_DockSpace->HeightMode = UISizeMode::Fill;

        // Default Noesis Studio layout:
        // Left-Top: Add Element | Left-Bottom: Navigator
        // Center-Top: Viewport + XML Code | Center-Bottom: Animation Timeline
        // Right: Properties + Data + Resources
        m_DockSpace->AddPanel("Viewport",    m_ViewportPanel,   UIDockDropZone::Center, "", 1.0f);
        m_DockSpace->AddPanel("XML Code",    m_CodePanel,       UIDockDropZone::Center, "Viewport", 1.0f);
        m_DockSpace->AddPanel("Animation",   m_TimelinePanel,   UIDockDropZone::Bottom, "Viewport", 0.24f);
        m_DockSpace->AddPanel("Add Element", m_AddElementPanel, UIDockDropZone::OuterLeft, "", 0.21f);
        m_DockSpace->AddPanel("Navigator",   m_NavigatorPanel,  UIDockDropZone::Bottom, "Add Element", 0.48f);
        m_DockSpace->AddPanel("Properties",  m_PropertiesPanel, UIDockDropZone::OuterRight, "", 0.24f);
        m_DockSpace->AddPanel("Data",        m_DataPanel,       UIDockDropZone::Center, "Properties", 1.0f);
        m_DockSpace->AddPanel("Resources",   m_ResourcesPanel,  UIDockDropZone::Center, "Properties", 1.0f);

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

        auto bar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        bar->Dock = UIDock::Top;
        bar->HeightMode = UISizeMode::Fixed;
        bar->FixedSize = { 0.0f, 36.0f };
        bar->StyleClass = "TopBar";
        bar->DrawBackground = true;
        bar->Padding = UIThickness::Symmetric(8.0f, 4.0f);

        m_TemplateDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "Hytale HUD", "Minecraft Launcher", "Ombras Select", "AAA Settings", "Blank Canvas" }, 0,
            [this](int idx) { LoadTemplate(idx); });
        m_TemplateDrop->WidthMode = UISizeMode::Fixed;
        m_TemplateDrop->FixedSize = { 160.0f, 26.0f };
        m_TemplateDrop->VAlign = UIAlignment::Center;
        bar->AddChild(m_TemplateDrop);

        auto addFlatBtn = [&](const char* name, EditorIcon ic, const char* tip, std::function<void()> fn)
        {
            auto b = MakeUI<StudioIconButton>(ic, tip, std::move(fn), false, 28.0f);
            b->Name = name;
            b->VAlign = UIAlignment::Center;
            bar->AddChild(b);
        };
        addFlatBtn("BtnUndo",      EditorIcon::Undo,      "Undo (Ctrl+Z)",      [this]() { Undo(); });
        addFlatBtn("BtnRedo",      EditorIcon::Redo,      "Redo (Ctrl+Y)",      [this]() { Redo(); });
        addFlatBtn("BtnDuplicate", EditorIcon::Duplicate, "Duplicate (Ctrl+D)", [this]() { DuplicateSelected(); });
        addFlatBtn("BtnDelete",    EditorIcon::Trash,     "Delete (Del)",       [this]() { DeleteSelected(); });

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        m_PlayBtn = MakeUI<UIButton>("Start", [this]()
        {
            SetViewMode(m_ViewMode == EditorViewMode::Play ? EditorViewMode::Design : EditorViewMode::Play);
        });
        m_PlayBtn->Name = "BtnPlayMode";
        m_PlayBtn->StyleClasses.push_back("compact");
        m_PlayBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_PlayBtn);

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        auto artDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "748 x 492", "960 x 540", "1280 x 720", "1920 x 1080", "Phone 390", "Fill Stage" }, 0,
            [this](int idx)
            {
                if (idx == 0) { SetArtboardSize(748, 492, "748x492"); m_StageZoom = 1.0f; }
                else if (idx == 1) { SetArtboardSize(960, 540, "960x540"); m_StageZoom = 0.78f; }
                else if (idx == 2) { SetArtboardSize(1280, 720, "1280x720"); m_StageZoom = 0.58f; }
                else if (idx == 3) { SetArtboardSize(1920, 1080, "1920x1080"); m_StageZoom = 0.40f; }
                else if (idx == 4) { SetArtboardSize(390, 680, "390x680"); m_StageZoom = 0.72f; }
                else { SetArtboardSize(0, 0, "Fill"); m_StageZoom = 1.0f; }
                m_StagePan = { 0.0f, 0.0f };
                if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
                UpdateZoomLabel();
            });
        artDrop->WidthMode = UISizeMode::Fixed;
        artDrop->FixedSize = { 112.0f, 26.0f };
        artDrop->VAlign = UIAlignment::Center;
        bar->AddChild(artDrop);

        addFlatBtn("BtnZoomOut", EditorIcon::ZoomOut, "Zoom Out", [this]()
        {
            m_StageZoom = std::clamp(m_StageZoom * 0.9f, 0.25f, 3.0f);
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
            UpdateZoomLabel();
        });
        m_ZoomLabel = MakeUI<UILabel>("100%", 14.5f);
        m_ZoomLabel->VAlign = UIAlignment::Center;
        m_ZoomLabel->InlineStyle.TextToken = "$TextMuted";
        bar->AddChild(m_ZoomLabel);
        addFlatBtn("BtnZoomIn", EditorIcon::ZoomIn, "Zoom In", [this]()
        {
            m_StageZoom = std::clamp(m_StageZoom * 1.1f, 0.25f, 3.0f);
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
            UpdateZoomLabel();
        });
        addFlatBtn("BtnResetView", EditorIcon::ResetView, "Reset Pan & Zoom (100%)", [this]()
        {
            m_StagePan = { 0.0f, 0.0f };
            m_StageZoom = 1.0f;
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
            UpdateZoomLabel();
        });

        root->AddChild(bar);

        // Stage canvas (unclamped artboard layout so 800x520 / 1280x720 / resize handles never squash)
        m_StageContainer = MakeUI<StageCanvasBox>();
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
            nullptr, m_ArtboardFrame.get(), &m_ArtboardSize, &m_Selected, &m_StagePan, &m_StageZoom,
            [this](UIElement* picked) { SelectElement(picked); },
            [this]() { PushUndoSnapshot(); },
            [this]() { RebuildInspector(); RefreshCodeView(); },
            [this]() { UpdateZoomLabel(); },
            [this](const std::string& tag, UIElement* target, UIVec2 layoutPos)
            {
                AddWidgetToSelected(tag, target, &layoutPos);
            });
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

        // Live XML Autocompletion & Snippet Insert Bar (Noesis-style XAML helper)
        auto acRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        auto acLbl = MakeUI<UILabel>("Snippets:", 13.0f);
        acLbl->InlineStyle.TextToken = "$TextMuted";
        acLbl->VAlign = UIAlignment::Center;
        acRow->AddChild(acLbl);
        struct Snippet { const char* Label; const char* Code; };
        static constexpr Snippet kSnippets[] = {
            { "<Image>",     "\n<Image Src=\"assets/templates/mc_grass.png\" Width=\"48\" Height=\"48\" Stretch=\"Uniform\" />" },
            { "<Path>",      "\n<Path Data=\"M 12 2 L 21 12 L 12 22 L 3 12 Z\" ViewBox=\"0, 0, 24, 24\" Size=\"24\" Stroke=\"#F5C451\" StrokeWidth=\"2\" />" },
            { "{Binding}",   " Text=\"{Binding ScreenTitle}\"" },
            { "Font=\"Bold\""," Font=\"Bold\"" },
            { "Shadow",      " ShadowColor=\"#000000CC\" ShadowBlur=\"14\" ShadowOffset=\"0, 4\"" }
        };
        for (const auto& sn : kSnippets)
        {
            auto sb = MakeUI<UIButton>(sn.Label, [this, code = std::string(sn.Code)]()
            {
                if (!m_CodeEditor) return;
                m_CodeEditor->Text += code;
                ValidateCodeLive();
                SetStatus("Inserted XML snippet.");
            });
            sb->StyleClasses.push_back("compact");
            sb->VAlign = UIAlignment::Center;
            acRow->AddChild(sb);
        }
        acRow->AddChild(MakeUI<UISpacer>(1.0f));
        m_CodeValidationLabel = MakeUI<UILabel>("Valid XML", 13.0f);
        m_CodeValidationLabel->InlineStyle.TextColor = UIColor{ 0.30f, 0.85f, 0.55f, 1.0f };
        m_CodeValidationLabel->VAlign = UIAlignment::Center;
        acRow->AddChild(m_CodeValidationLabel);
        pane->AddChild(acRow);

        m_CodeEditor = MakeUI<UITextArea>("", "<DockPanel>...</DockPanel>");
        m_CodeEditor->WidthMode = UISizeMode::Fill;
        m_CodeEditor->HeightMode = UISizeMode::Fill;
        m_CodeEditor->OnChanged = [this](const std::string&) { ValidateCodeLive(); };
        pane->AddChild(m_CodeEditor);
        return pane;
    }

    void UIEditorWorkspace::ValidateCodeLive()
    {
        if (!m_CodeEditor || !m_CodeValidationLabel) return;
        std::string err;
        Ref<UIElement> test = UIMarkup::LoadXmlString(m_CodeEditor->Text, &err);
        if (test)
        {
            m_CodeValidationLabel->Text = "Valid XML";
            m_CodeValidationLabel->InlineStyle.TextColor = UIColor{ 0.30f, 0.85f, 0.55f, 1.0f };
        }
        else
        {
            m_CodeValidationLabel->Text = "Error: " + err;
            m_CodeValidationLabel->InlineStyle.TextColor = UIColor{ 0.96f, 0.42f, 0.46f, 1.0f };
        }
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
        m_PaletteList = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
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

        struct PaletteEntry { EditorIcon Icon; const char* Tag; const char* Display; };
        auto addGroup = [&](const char* heading, std::initializer_list<PaletteEntry> items)
        {
            std::vector<PaletteEntry> matched;
            for (const auto& it : items)
            {
                if (filterLow.empty() || ToLowerStr(it.Tag).find(filterLow) != std::string::npos ||
                    ToLowerStr(it.Display).find(filterLow) != std::string::npos)
                    matched.push_back(it);
            }
            if (matched.empty()) return;

            auto sec = MakeUI<UICollapsingHeader>(heading, true);
            // 4-column borderless icon grid — exact Noesis Studio style!
            auto grid = MakeUI<UIGrid>(
                std::vector<UIGridLength>{
                    UIGridLength::Star(1.0f), UIGridLength::Star(1.0f),
                    UIGridLength::Star(1.0f), UIGridLength::Star(1.0f)
                },
                std::vector<UIGridLength>{}, 4.0f, 4.0f);
            grid->AutoFlow = true;
            grid->WidthMode = UISizeMode::Fill;
            for (const auto& it : matched)
            {
                auto tile = MakeUI<PaletteTileButton>(it.Icon, it.Tag, it.Display, [this, t = std::string(it.Tag)]()
                {
                    AddWidgetToSelected(t);
                });
                tile->Name = std::string("Add_") + it.Tag;
                grid->AddChild(tile);
            }
            sec->AddContent(grid);
            m_PaletteList->AddChild(sec);
        };

        addGroup("Panels and Layout", {
            { EditorIcon::LayoutGrid,    "Grid",       "Grid" },
            { EditorIcon::LayoutCanvas,  "Canvas",     "Canvas" },
            { EditorIcon::LayoutVStack,  "VStack",     "VStack" },
            { EditorIcon::LayoutHStack,  "HStack",     "HStack" },
            { EditorIcon::LayoutDock,    "DockPanel",  "Dock" },
            { EditorIcon::LayoutOverlay, "Overlay",    "Overlay" },
            { EditorIcon::LayoutScroll,  "ScrollView", "Scroll" },
            { EditorIcon::LayoutSpacer,  "Spacer",     "Spacer" }
        });
        addGroup("Basic Input", {
            { EditorIcon::WidgetButton,   "Button",       "Button" },
            { EditorIcon::WidgetLabel,    "Label",        "Label" },
            { EditorIcon::WidgetInput,    "TextInput",    "Input" },
            { EditorIcon::WidgetSlider,   "Slider",       "Slider" },
            { EditorIcon::WidgetToggle,   "ToggleSwitch", "Toggle" },
            { EditorIcon::WidgetCheck,    "CheckBox",     "Check" },
            { EditorIcon::WidgetProgress, "ProgressBar",  "Progress" },
            { EditorIcon::WidgetBadge,    "Badge",        "Badge" },
            { EditorIcon::Palette,        "Image",        "Image" },
            { EditorIcon::Animation,      "Path",         "Path" },
            { EditorIcon::Resources,      "Icon",         "Icon" },
            { EditorIcon::LayoutCanvas,   "Box",          "Box" }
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
        m_TreeView->RowHeight = 29.0f;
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
        m_TreeView->OnDropNode = [this](uint64_t draggedId, uint64_t targetId)
        {
            auto itD = m_TreeNodeMap.find(draggedId);
            auto itT = m_TreeNodeMap.find(targetId);
            if (itD != m_TreeNodeMap.end() && itT != m_TreeNodeMap.end())
            {
                Ref<UIElement> dragged = itD->second.Lock();
                Ref<UIElement> target  = itT->second.Lock();
                if (dragged && target)
                    ReparentElement(dragged.get(), target.get());
            }
        };
        m_TreeView->OnDeleteRequested = [this]() { DeleteSelected(); };
        pane->AddChild(m_TreeView);
        return pane;
    }

    Ref<UIElement> UIEditorWorkspace::BuildTimelinePanel()
    {
        auto root = MakeUI<UIDockPanel>(true, 0.0f);
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;

        // Transport bar (Noesis Studio Animation Timeline controls)
        auto bar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        bar->Dock = UIDock::Top;
        bar->HeightMode = UISizeMode::Fixed;
        bar->FixedSize = { 0.0f, 32.0f };
        bar->StyleClass = "TopBar";
        bar->DrawBackground = true;
        bar->Padding = UIThickness::Symmetric(8.0f, 3.0f);

        auto skipBtn = MakeUI<StudioIconButton>(EditorIcon::SkipStart, "Jump to 0.00s", [this]()
        {
            m_Storyboard.CurrentTime = 0.0f;
            EvaluateStoryboardAt(0.0f);
        }, false, 24.0f);
        skipBtn->VAlign = UIAlignment::Center;
        bar->AddChild(skipBtn);

        m_AnimPlayBtn = MakeUI<StudioIconButton>(EditorIcon::Play, "Play / Pause Animation", [this]()
        {
            if (m_Storyboard.Playing)
            {
                m_Storyboard.Pause();
                m_AnimPlayBtn->Icon = EditorIcon::Play;
                m_AnimPlayBtn->Active = false;
            }
            else
            {
                if (m_Storyboard.CurrentTime >= m_Storyboard.Duration - 0.01f)
                    m_Storyboard.CurrentTime = 0.0f;
                m_Storyboard.Play();
                m_AnimPlayBtn->Icon = EditorIcon::Pause;
                m_AnimPlayBtn->Active = true;
            }
        }, false, 24.0f);
        m_AnimPlayBtn->Name = "BtnAnimPlay";
        m_AnimPlayBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_AnimPlayBtn);

        auto stopBtn = MakeUI<StudioIconButton>(EditorIcon::Stop, "Stop & Reset", [this]()
        {
            m_Storyboard.Stop();
            if (m_AnimPlayBtn) { m_AnimPlayBtn->Icon = EditorIcon::Play; m_AnimPlayBtn->Active = false; }
            EvaluateStoryboardAt(0.0f);
        }, false, 24.0f);
        stopBtn->VAlign = UIAlignment::Center;
        bar->AddChild(stopBtn);

        m_AnimLoopBtn = MakeUI<StudioIconButton>(EditorIcon::Loop, "Toggle Loop", [this]()
        {
            m_Storyboard.Loop = !m_Storyboard.Loop;
            m_AnimLoopBtn->Active = m_Storyboard.Loop;
        }, m_Storyboard.Loop, 24.0f);
        m_AnimLoopBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_AnimLoopBtn);

        m_AnimTimeLabel = MakeUI<UILabel>("0.00s / 2.00s", 14.0f);
        m_AnimTimeLabel->VAlign = UIAlignment::Center;
        m_AnimTimeLabel->Margin = { 6.0f, 0.0f, 6.0f, 0.0f };
        bar->AddChild(m_AnimTimeLabel);

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        auto propDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "Opacity", "TranslateX", "TranslateY", "ScaleX", "ScaleY", "Width", "Height" }, 0,
            [this](int idx) { m_SelectedAnimProp = static_cast<UIAnimProp>(idx); });
        propDrop->WidthMode = UISizeMode::Fixed;
        propDrop->FixedSize = { 108.0f, 24.0f };
        propDrop->VAlign = UIAlignment::Center;
        bar->AddChild(propDrop);

        auto addKfBtn = MakeUI<UIButton>("+ Keyframe", [this]()
        {
            Ref<UIElement> sel = m_Selected.Lock();
            if (!sel) return;
            if (sel->Name.empty())
                sel->Name = std::string(UIRegistry::Get().GetTagName(*sel)) + "_" + std::to_string(sel->GetId() % 1000);
            const float v = ReadAnimValueFromElement(*sel, m_SelectedAnimProp);
            m_Storyboard.FindOrAddTrack(sel->Name, m_SelectedAnimProp).SetKeyframe(m_Storyboard.CurrentTime, v);
            SetStatus("Keyframed " + sel->Name + "." + UIAnimPropName(m_SelectedAnimProp) + " at " + FormatSec(m_Storyboard.CurrentTime));
        });
        addKfBtn->Name = "BtnAddKeyframe";
        addKfBtn->StyleVariant = "primary";
        addKfBtn->StyleClasses.push_back("compact");
        addKfBtn->VAlign = UIAlignment::Center;
        bar->AddChild(addKfBtn);

        auto clearBtn = MakeUI<UIButton>("Clear", [this]()
        {
            m_Storyboard.Tracks.clear();
            SetStatus("Cleared animation tracks.");
        });
        clearBtn->StyleClasses.push_back("compact");
        clearBtn->VAlign = UIAlignment::Center;
        bar->AddChild(clearBtn);

        root->AddChild(bar);

        m_TimelineCanvas = MakeUI<TimelineCanvasWidget>(&m_Storyboard, [this](float t)
        {
            EvaluateStoryboardAt(t);
        });
        root->AddChild(m_TimelineCanvas);
        return root;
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

    Ref<UIElement> UIEditorWorkspace::BuildDataPanel()
    {
        auto root = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;
        root->Padding = UIThickness::All(8.0f);

        auto info = MakeUI<UILabel>("Design-Time Data Sets & {Binding} Preview", 13.5f);
        info->InlineStyle.TextToken = "$TextMuted";
        root->AddChild(info);

        // Noesis-style Design-Time Data Set Switcher (live previews different game states!)
        auto dsRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        auto addDsBtn = [&](const char* lbl, int idx)
        {
            auto b = MakeUI<UIButton>(lbl, [this, idx]() { ApplyDataSet(idx); });
            b->StyleClasses.push_back("compact");
            b->WidthMode = UISizeMode::Fill;
            dsRow->AddChild(b);
        };
        addDsBtn("Default State", 0);
        addDsBtn("Combat / Alt",  1);
        addDsBtn("Critical / Dev", 2);
        root->AddChild(dsRow);

        auto addRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        auto keyIn = MakeUI<UITextInput>("", "Key (e.g. Score)");
        keyIn->WidthMode = UISizeMode::Fill;
        auto valIn = MakeUI<UITextInput>("", "Value");
        valIn->WidthMode = UISizeMode::Fill;
        auto addBtn = MakeUI<UIButton>("Add", [this, keyIn, valIn]()
        {
            if (keyIn->Text.empty()) return;
            m_DataContext.Set(keyIn->Text, valIn->Text);
            keyIn->Text.clear();
            valIn->Text.clear();
            ApplyDataContext();
            RebuildDataPanel();
        });
        addBtn->StyleVariant = "primary";
        addBtn->StyleClasses.push_back("compact");
        addRow->AddChild(keyIn);
        addRow->AddChild(valIn);
        addRow->AddChild(addBtn);
        root->AddChild(addRow);

        auto scroll = MakeUI<UIScrollView>();
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        m_DataList = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        m_DataList->WidthMode = UISizeMode::Fill;
        scroll->AddChild(m_DataList);
        root->AddChild(scroll);

        RebuildDataPanel();
        return root;
    }

    Ref<UIElement> UIEditorWorkspace::BuildResourcesPanel()
    {
        auto root = MakeUI<UIScrollView>();
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;
        root->Padding = UIThickness::All(8.0f);

        auto stack = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        stack->WidthMode = UISizeMode::Fill;

        auto tokSec = MakeUI<UICollapsingHeader>("Color Resources ($Tokens)", true);
        m_ThemeList = MakeUI<UIStackBox>(UIOrientation::Vertical, 5.0f);
        m_ThemeList->WidthMode = UISizeMode::Fill;
        tokSec->AddContent(m_ThemeList);
        stack->AddChild(tokSec);

        // Font Assets browser (click to apply registered SIL OFL fonts to selected element)
        auto fontSec = MakeUI<UICollapsingHeader>("Font Assets (.ttf)", true);
        auto fontRow = MakeUI<UIWrapBox>(4.0f, 4.0f);
        fontRow->WidthMode = UISizeMode::Fill;
        for (const char* fname : { "Regular", "SemiBold", "Bold", "Fantasy", "Pixel" })
        {
            auto fb = MakeUI<UIButton>(fname, [this, fn = std::string(fname)]()
            {
                if (Ref<UIElement> sel = m_Selected.Lock())
                {
                    PushUndoSnapshot();
                    sel->FontName = fn;
                    RebuildInspector();
                    RefreshCodeView();
                    SetStatus("Applied font '" + fn + "' to " + (sel->Name.empty() ? "element" : sel->Name));
                }
            });
            fb->StyleClasses.push_back("compact");
            fb->FontName = fname;
            fontRow->AddChild(fb);
        }
        fontSec->AddContent(fontRow);
        stack->AddChild(fontSec);

        // Bitmap Image Assets browser (click to insert <Image Src="..." /> onto canvas)
        auto imgSec = MakeUI<UICollapsingHeader>("Image Assets (click to insert)", false);
        auto imgCol = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
        imgCol->WidthMode = UISizeMode::Fill;
        for (const char* asset : {
            "assets/templates/hytale_world.jpg",
            "assets/templates/minecraft_keyart.jpg",
            "assets/templates/fantasy_backdrop.jpg",
            "assets/templates/ombras_1.jpg",
            "assets/templates/mc_grass.png",
            "assets/templates/mc_steve.png",
            "assets/templates/item_sword.png",
            "assets/templates/item_potion.png"
        })
        {
            const std::string label = std::filesystem::path(asset).filename().string();
            auto ib = MakeUI<UIButton>(label, [this, src = std::string(asset)]()
            {
                PushUndoSnapshot();
                auto img = CreateRef<UIImage>();
                img->SetSource(src);
                img->Stretch = UIImageStretch::UniformToFill;
                img->WidthMode = UISizeMode::Fixed;
                img->HeightMode = UISizeMode::Fixed;
                img->FixedSize = { 128.0f, 96.0f };
                UIElement* target = m_DocRoot.get();
                if (Ref<UIElement> sel = m_Selected.Lock(); sel && IsContainerTag(UIRegistry::Get().GetTagName(*sel)))
                    target = sel.get();
                if (target)
                {
                    target->AddChild(img);
                    SelectElement(img.get());
                    RebuildHierarchy();
                    RefreshCodeView();
                    SetStatus("Inserted Image '" + src + "'");
                }
            });
            ib->StyleClasses.push_back("compact");
            ib->WidthMode = UISizeMode::Fill;
            imgCol->AddChild(ib);
        }
        imgSec->AddContent(imgCol);
        stack->AddChild(imgSec);

        auto cssSec = MakeUI<UICollapsingHeader>("Stylesheet (.nstyle CSS)", true);
        m_CssEditor = MakeUI<UITextArea>(m_CustomCss, ".my-class { background: #2B2B2E; }");
        m_CssEditor->WidthMode = UISizeMode::Fill;
        m_CssEditor->HeightMode = UISizeMode::Fixed;
        m_CssEditor->FixedSize = { 0.0f, 150.0f };
        cssSec->AddContent(m_CssEditor);
        auto applyCss = MakeUI<UIButton>("Apply CSS Rules", [this]()
        {
            UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
            if (ctx && ctx->GetTheme() && m_CssEditor)
            {
                m_CustomCss = m_CssEditor->Text;
                if (ctx->GetTheme()->LoadFromCssString(m_CustomCss))
                    SetStatus("Applied .nstyle CSS rules.");
                else
                    SetStatus("CSS syntax error.");
            }
        });
        applyCss->StyleVariant = "primary";
        applyCss->StyleClasses.push_back("compact");
        cssSec->AddContent(applyCss);
        stack->AddChild(cssSec);

        root->AddChild(stack);
        RebuildResourcesPanel();
        return root;
    }

    void UIEditorWorkspace::ApplyDataContext()
    {
        if (m_DocRoot)
            m_DataContext.ApplyToTree(m_DocRoot.get());
    }

    void UIEditorWorkspace::EvaluateStoryboardAt(float timeSeconds)
    {
        m_Storyboard.CurrentTime = std::clamp(timeSeconds, 0.0f, std::max(0.1f, m_Storyboard.Duration));
        if (m_DocRoot)
        {
            m_Storyboard.Evaluate(m_Storyboard.CurrentTime, [this](const std::string& targetName, UIAnimProp prop, float val)
            {
                if (UIElement* el = UIDataContext::FindByName(m_DocRoot.get(), targetName))
                    ApplyAnimValueToElement(*el, prop, val);
            });
        }
        UpdateTimelineTimeLabel();
    }

    void UIEditorWorkspace::UpdateTimelineTimeLabel()
    {
        if (m_AnimTimeLabel)
            m_AnimTimeLabel->Text = FormatSec(m_Storyboard.CurrentTime) + " / " + FormatSec(m_Storyboard.Duration);
    }

    void UIEditorWorkspace::ApplyDataSet(int presetIndex)
    {
        if (m_CurrentTemplate == 0)
        {
            if (presetIndex == 0)
            {
                m_DataContext.Set("ScreenTitle", "EMERALD GROVE  -  ZONE 1");
                m_DataContext.Set("Level", "LVL 24");
                m_DataContext.Set("Health", "0.86");
                m_DataContext.Set("HealthText", "430 / 500");
                m_DataContext.Set("Stamina", "0.78");
                m_DataContext.Set("StaminaText", "78 / 100");
                m_DataContext.Set("Mana", "0.66");
            }
            else if (presetIndex == 1)
            {
                m_DataContext.Set("ScreenTitle", "WHISPERING RUINS  -  COMBAT");
                m_DataContext.Set("Level", "LVL 24");
                m_DataContext.Set("Health", "0.34");
                m_DataContext.Set("HealthText", "170 / 500");
                m_DataContext.Set("Stamina", "0.28");
                m_DataContext.Set("StaminaText", "28 / 100");
                m_DataContext.Set("Mana", "0.42");
            }
            else
            {
                m_DataContext.Set("ScreenTitle", "TRORK CITADEL  -  BOSS");
                m_DataContext.Set("Level", "LVL 25");
                m_DataContext.Set("Health", "0.14");
                m_DataContext.Set("HealthText", "70 / 500");
                m_DataContext.Set("Stamina", "0.10");
                m_DataContext.Set("StaminaText", "10 / 100");
                m_DataContext.Set("Mana", "0.95");
            }
        }
        else if (m_CurrentTemplate == 1)
        {
            if (presetIndex == 0)
            {
                m_DataContext.Set("AccountName", "Alex_Builder");
                m_DataContext.Set("VersionName", "Latest release");
                m_DataContext.Set("VersionNumber", "1.21.4");
            }
            else if (presetIndex == 1)
            {
                m_DataContext.Set("AccountName", "Steve_Dev");
                m_DataContext.Set("VersionName", "Latest snapshot");
                m_DataContext.Set("VersionNumber", "25w08a");
            }
            else
            {
                m_DataContext.Set("AccountName", "NoxModder");
                m_DataContext.Set("VersionName", "Fabric Loader");
                m_DataContext.Set("VersionNumber", "1.21.4-fabric");
            }
        }
        else if (m_CurrentTemplate == 2)
        {
            if (presetIndex == 0)
            {
                m_DataContext.Set("ScreenTitle", "OMBRAS");
                m_DataContext.Set("Username", "valeria_07");
                m_DataContext.Set("SelectedClass", "DESPAIR  -  ASHEN PALADIN");
            }
            else if (presetIndex == 1)
            {
                m_DataContext.Set("ScreenTitle", "OMBRAS");
                m_DataContext.Set("Username", "kaelen_rx");
                m_DataContext.Set("SelectedClass", "FEAR  -  SHADOW RANGER");
            }
            else
            {
                m_DataContext.Set("ScreenTitle", "OMBRAS");
                m_DataContext.Set("Username", "nyx_arcana");
                m_DataContext.Set("SelectedClass", "REGRET  -  SOUL NECROMANCER");
            }
        }
        ApplyDataContext();
        RebuildDataPanel();
        SetStatus("Switched Design-Time Data Set.");
    }

    void UIEditorWorkspace::InitTemplateSampleDataAndAnim(int templateIndex)
    {
        m_CurrentTemplate = templateIndex;
        m_Storyboard = UIStoryboard{};
        m_Storyboard.Name = "HUDIntro";
        m_Storyboard.Duration = 2.0f;
        m_Storyboard.Loop = true;

        m_DataContext = UIDataContext{};
        if (templateIndex == 0)
        {
            // Hytale HUD declarative {Binding ...} data & intro animation
            m_DataContext.Set("ScreenTitle", "EMERALD GROVE  -  ZONE 1");
            m_DataContext.Set("Level", "LVL 24");
            m_DataContext.Set("Health", "0.86");
            m_DataContext.Set("HealthText", "430 / 500");
            m_DataContext.Set("Stamina", "0.78");
            m_DataContext.Set("StaminaText", "78 / 100");
            m_DataContext.Set("Mana", "0.66");

            auto& t1 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::TranslateY);
            t1.SetKeyframe(0.0f, -20.0f);
            t1.SetKeyframe(0.6f, 0.0f, UIEasing::EaseOutBack);
            auto& t2 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::Opacity);
            t2.SetKeyframe(0.0f, 0.15f);
            t2.SetKeyframe(0.5f, 1.0f, UIEasing::EaseOutCubic);
            auto& t3 = m_Storyboard.FindOrAddTrack("HotbarCluster", UIAnimProp::TranslateY);
            t3.SetKeyframe(0.0f, 30.0f);
            t3.SetKeyframe(0.8f, 0.0f, UIEasing::EaseOutBack);
            m_Storyboard.CurrentTime = 1.0f;
        }
        else if (templateIndex == 1)
        {
            // Minecraft Launcher bindings & animations
            m_Storyboard.Name = "LauncherIntro";
            m_DataContext.Set("AccountName", "Alex_Builder");
            m_DataContext.Set("VersionName", "Latest release");
            m_DataContext.Set("VersionNumber", "1.21.4");

            auto& t1 = m_Storyboard.FindOrAddTrack("TitleBanner", UIAnimProp::TranslateY);
            t1.SetKeyframe(0.0f, -24.0f);
            t1.SetKeyframe(0.65f, 0.0f, UIEasing::EaseOutBack);
            auto& t2 = m_Storyboard.FindOrAddTrack("PlayBtnFrame", UIAnimProp::TranslateY);
            t2.SetKeyframe(0.0f, 22.0f);
            t2.SetKeyframe(0.75f, 0.0f, UIEasing::EaseOutBack);
            m_Storyboard.CurrentTime = 1.0f;
        }
        else if (templateIndex == 2)
        {
            // Ombras Character Select (Noesis showcase)
            m_Storyboard.Name = "OmbrasReveal";
            m_DataContext.Set("ScreenTitle", "OMBRAS");
            m_DataContext.Set("Username", "valeria_07");
            m_DataContext.Set("SelectedClass", "DESPAIR  -  ASHEN PALADIN");

            auto& t1 = m_Storyboard.FindOrAddTrack("Card1", UIAnimProp::TranslateY);
            t1.SetKeyframe(0.0f, 26.0f);
            t1.SetKeyframe(0.65f, 0.0f, UIEasing::EaseOutCubic);
            auto& t2 = m_Storyboard.FindOrAddTrack("Card2", UIAnimProp::TranslateY);
            t2.SetKeyframe(0.0f, 34.0f);
            t2.SetKeyframe(0.75f, 0.0f, UIEasing::EaseOutCubic);
            auto& t3 = m_Storyboard.FindOrAddTrack("Card3", UIAnimProp::TranslateY);
            t3.SetKeyframe(0.0f, 42.0f);
            t3.SetKeyframe(0.85f, 0.0f, UIEasing::EaseOutCubic);
            m_Storyboard.CurrentTime = 1.0f;
        }
        else if (templateIndex == 3)
        {
            // AAA Settings bindings & animations
            m_Storyboard.Name = "SettingsIntro";
            m_DataContext.Set("ScreenTitle", "SYSTEM SETTINGS");
            m_DataContext.Set("PlayerName", "Vanguard_07");
            m_DataContext.Set("Volume", "0.78");
            m_DataContext.Set("Quality", "0.85");
            m_DataContext.Set("Version", "DX12 / VK");

            auto& t1 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::TranslateY);
            t1.SetKeyframe(0.0f, -18.0f);
            t1.SetKeyframe(0.6f, 0.0f, UIEasing::EaseOutBack);
            auto& t2 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::Opacity);
            t2.SetKeyframe(0.0f, 0.15f);
            t2.SetKeyframe(0.5f, 1.0f, UIEasing::EaseOutCubic);
            auto& t3 = m_Storyboard.FindOrAddTrack("ControlsGrid", UIAnimProp::Opacity);
            t3.SetKeyframe(0.0f, 0.0f);
            t3.SetKeyframe(0.3f, 0.0f);
            t3.SetKeyframe(1.0f, 1.0f, UIEasing::EaseOutCubic);
            m_Storyboard.CurrentTime = 1.0f;
        }
        ApplyDataContext();
        UpdateTimelineTimeLabel();
        RebuildDataPanel();
    }

    void UIEditorWorkspace::SetViewMode(EditorViewMode mode)
    {
        m_ViewMode = mode;
        const bool isPlay = (mode == EditorViewMode::Play);
        if (m_PlayBtn)
        {
            m_PlayBtn->SetText(isPlay ? "Stop" : "Start");
            m_PlayBtn->StyleVariant = isPlay ? "primary" : "";
        }
        if (m_StageInteraction)
            m_StageInteraction->Visible = !isPlay;
        if (mode == EditorViewMode::Code)
            FocusDockPanel("XML Code");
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
        if (m_TemplateDrop && m_TemplateDrop->GetSelectedIndex() != templateIndex)
            m_TemplateDrop->SetSelectedIndex(templateIndex, false);
        m_HasWatchedFile = false;
        m_UndoStack.clear();
        m_RedoStack.clear();
        std::string err;
        Ref<UIElement> doc = UIMarkup::LoadXmlString(kTemplates[templateIndex], &err);
        if (!doc) doc = MakeUI<UICanvas>();
        AttachDocument(doc);
        InitTemplateSampleDataAndAnim(templateIndex);
        static constexpr const char* kTemplateNames[] = {
            "Hytale HUD", "Minecraft Launcher", "Ombras Select", "AAA Settings", "Blank Canvas"
        };
        SetStatus(std::string("Loaded template: ") + kTemplateNames[templateIndex]);
    }

    bool UIEditorWorkspace::LoadDocument(const std::filesystem::path& path)
    {
        std::string err;
        Ref<UIElement> loaded = UIMarkup::LoadUI(path, &err);
        if (!loaded) { SetStatus("Load failed: " + err); return false; }
        m_CurrentPath = path;
        std::error_code ec;
        if (std::filesystem::exists(path, ec))
        {
            m_WatchedWriteTime = std::filesystem::last_write_time(path, ec);
            m_HasWatchedFile = !ec;
        }
        m_UndoStack.clear();
        m_RedoStack.clear();
        AttachDocument(loaded);
        ApplyDataContext();
        SetStatus("Loaded '" + path.string() + "' (hot-reload active)");
        return true;
    }

    bool UIEditorWorkspace::SaveDocument(const std::filesystem::path& path)
    {
        if (!m_DocRoot) return false;
        if (UIMarkup::SaveXmlFile(*m_DocRoot, path))
        {
            m_CurrentPath = path;
            std::error_code ec;
            m_WatchedWriteTime = std::filesystem::last_write_time(path, ec);
            m_HasWatchedFile = !ec;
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
        RebuildResourcesPanel();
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
                ? UIColor{ 0.431f, 0.702f, 1.000f, 1.0f }
                : UIColor{ 0.780f, 0.780f, 0.820f, 1.0f };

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

        auto hdr = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
        hdr->WidthMode = UISizeMode::Fill;
        hdr->Padding = UIThickness::Symmetric(4.0f, 2.0f);

        auto ic = MakeUI<InlineTagIcon>(IconForTag(tag));
        ic->VAlign = UIAlignment::Center;
        hdr->AddChild(ic);

        auto tagLbl = MakeUI<UILabel>(std::string(tag), 15.0f);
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
                std::vector<UIGridLength>{ UIGridLength::Px(84.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 8.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(label, 14.5f);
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

        // 4-box Noesis-style Margin (L, T, R, B)
        if (matchProp("Margin"))
        {
            hasLayout = true;
            auto marGrid = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 4.0f, 4.0f);
            marGrid->AutoFlow = true; marGrid->WidthMode = UISizeMode::Fill;
            auto mL = makeDrag(sel->Margin.Left,   0.5f, 0.0f, 200.0f, "L {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Margin.Left = v; });
            auto mT = makeDrag(sel->Margin.Top,    0.5f, 0.0f, 200.0f, "T {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Margin.Top = v; });
            auto mR = makeDrag(sel->Margin.Right,  0.5f, 0.0f, 200.0f, "R {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Margin.Right = v; });
            auto mB = makeDrag(sel->Margin.Bottom, 0.5f, 0.0f, 200.0f, "B {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Margin.Bottom = v; });
            for (auto* d : { mL.get(), mT.get(), mR.get(), mB.get() }) d->WidthMode = UISizeMode::Fill;
            marGrid->AddChild(mL); marGrid->AddChild(mT); marGrid->AddChild(mR); marGrid->AddChild(mB);
            layoutSec->AddContent(makeRow("Margin", marGrid));
        }

        // 4-box Padding (L, T, R, B)
        if (matchProp("Padding"))
        {
            hasLayout = true;
            auto padGrid = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 4.0f, 4.0f);
            padGrid->AutoFlow = true; padGrid->WidthMode = UISizeMode::Fill;
            auto pL = makeDrag(sel->Padding.Left,   0.5f, 0.0f, 200.0f, "L {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Padding.Left = v; });
            auto pT = makeDrag(sel->Padding.Top,    0.5f, 0.0f, 200.0f, "T {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Padding.Top = v; });
            auto pR = makeDrag(sel->Padding.Right,  0.5f, 0.0f, 200.0f, "R {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Padding.Right = v; });
            auto pB = makeDrag(sel->Padding.Bottom, 0.5f, 0.0f, 200.0f, "B {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->Padding.Bottom = v; });
            for (auto* d : { pL.get(), pT.get(), pR.get(), pB.get() }) d->WidthMode = UISizeMode::Fill;
            padGrid->AddChild(pL); padGrid->AddChild(pT); padGrid->AddChild(pR); padGrid->AddChild(pB);
            layoutSec->AddContent(makeRow("Padding", padGrid));
        }

        if (matchProp("Horizontal Alignment"))
        {
            hasLayout = true;
            auto hAlignBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
            const std::tuple<const char*, EditorIcon, UIAlignment> hAligns[4] = {
                { "HAlign_Start",   EditorIcon::AlignLeft,     UIAlignment::Start },
                { "HAlign_Center",  EditorIcon::AlignCenterH,  UIAlignment::Center },
                { "HAlign_End",     EditorIcon::AlignRight,    UIAlignment::End },
                { "HAlign_Stretch", EditorIcon::AlignStretchH, UIAlignment::Stretch }
            };
            for (const auto& [nm, aic, al] : hAligns)
            {
                auto btn = MakeUI<StudioIconButton>(aic, "Horizontal Alignment", [this, weakSel, al]()
                {
                    if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->HAlign = al; RebuildInspector(); }
                }, sel->HAlign == al, 28.0f);
                btn->Name = nm;
                hAlignBar->AddChild(btn);
            }
            layoutSec->AddContent(makeRow("H Align", hAlignBar));
        }

        if (matchProp("Vertical Alignment"))
        {
            hasLayout = true;
            auto vAlignBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
            const std::tuple<const char*, EditorIcon, UIAlignment> vAligns[4] = {
                { "VAlign_Start",   EditorIcon::AlignTop,      UIAlignment::Start },
                { "VAlign_Center",  EditorIcon::AlignCenterV,  UIAlignment::Center },
                { "VAlign_End",     EditorIcon::AlignBottom,   UIAlignment::End },
                { "VAlign_Stretch", EditorIcon::AlignStretchV, UIAlignment::Stretch }
            };
            for (const auto& [nm, aic, al] : vAligns)
            {
                auto btn = MakeUI<StudioIconButton>(aic, "Vertical Alignment", [this, weakSel, al]()
                {
                    if (auto t = weakSel.Lock()) { PushUndoSnapshot(); t->VAlign = al; RebuildInspector(); }
                }, sel->VAlign == al, 28.0f);
                btn->Name = nm;
                vAlignBar->AddChild(btn);
            }
            layoutSec->AddContent(makeRow("V Align", vAlignBar));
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

        // --- 3. Appearance (Brush: None / Solid / Gradient, Border, Radius, Shadow) ---
        auto appSec = MakeUI<UICollapsingHeader>("Appearance", true);
        bool hasApp = false;

        if (matchProp("Visibility"))
        {
            hasApp = true;
            auto visDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Visible", "Hidden", "Collapsed" }, static_cast<int>(sel->Visibility),
                [this, weakSel](int idx) { if (auto t = weakSel.Lock()) { t->Visibility = static_cast<UIVisibility>(idx); RebuildHierarchy(); } });
            appSec->AddContent(makeRow("Visibility", visDrop));
        }
        if (matchProp("Opacity"))
        {
            hasApp = true;
            appSec->AddContent(makeRow("Opacity", MakeUI<UISlider>(sel->Opacity, 0.0f, 1.0f,
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->Opacity = v; })));
        }
        if (matchProp("Brush Fill Gradient"))
        {
            hasApp = true;
            const int brushMode = !sel->DrawBackground ? 0 : (sel->InlineStyle.UseGradient.value_or(false) ? 2 : 1);
            auto brushDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "None", "Solid Brush", "Linear Gradient" }, brushMode,
                [this, weakSel](int idx)
                {
                    if (auto t = weakSel.Lock())
                    {
                        t->DrawBackground = (idx > 0);
                        t->InlineStyle.UseGradient = (idx == 2);
                        if (idx == 2 && !t->InlineStyle.FillColorBottom)
                            t->InlineStyle.FillColorBottom = UIColor{ 0.12f, 0.25f, 0.48f, 1.0f };
                        RebuildInspector();
                    }
                });
            appSec->AddContent(makeRow("Brush", brushDrop));
        }
        if (matchProp("Background Color"))
        {
            hasApp = true;
            const UIColor initFill = sel->InlineStyle.FillColor.value_or(UIColor{ 0.169f, 0.169f, 0.180f, 1.0f });
            appSec->AddContent(makeRow("Color", MakeUI<UIColorEdit>(ctx, initFill, [weakSel](const UIColor& c)
            {
                if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.FillToken.clear(); t->InlineStyle.FillColor = c; }
            })));
            if (sel->InlineStyle.UseGradient.value_or(false))
            {
                const UIColor initBot = sel->InlineStyle.FillColorBottom.value_or(UIColor{ 0.12f, 0.25f, 0.48f, 1.0f });
                appSec->AddContent(makeRow("Grad End", MakeUI<UIColorEdit>(ctx, initBot, [weakSel](const UIColor& c)
                {
                    if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.UseGradient = true; t->InlineStyle.FillColorBottom = c; }
                })));
            }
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
        if (matchProp("Border"))
        {
            hasApp = true;
            auto brdRow = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Star(1.0f), UIGridLength::Px(64.0f) },
                std::vector<UIGridLength>{}, 4.0f, 0.0f);
            brdRow->AutoFlow = true; brdRow->WidthMode = UISizeMode::Fill;
            const UIColor initBrd = sel->InlineStyle.BorderColor.value_or(UIColor{ 0.220f, 0.220f, 0.239f, 1.0f });
            brdRow->AddChild(MakeUI<UIColorEdit>(ctx, initBrd, [weakSel](const UIColor& c)
            {
                if (auto t = weakSel.Lock()) { t->InlineStyle.BorderToken.clear(); t->InlineStyle.BorderColor = c; }
            }));
            auto brdW = makeDrag(sel->InlineStyle.BorderThickness.value_or(0.0f), 0.25f, 0.0f, 16.0f, "{:.1f}px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->InlineStyle.BorderThickness = v; });
            brdW->WidthMode = UISizeMode::Fill;
            brdRow->AddChild(brdW);
            appSec->AddContent(makeRow("Border", brdRow));
        }
        if (matchProp("Corner Radius"))
        {
            hasApp = true;
            const float initRad = sel->InlineStyle.CornerRadius ? sel->InlineStyle.CornerRadius->TopLeft : 4.0f;
            appSec->AddContent(makeRow("Radius", makeDrag(initRad, 0.5f, 0.0f, 64.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->InlineStyle.CornerRadius = UICornerRadius::All(v); })));
        }
        if (matchProp("Shadow Blur"))
        {
            hasApp = true;
            appSec->AddContent(makeRow("Shadow", makeDrag(sel->InlineStyle.ShadowBlur.value_or(0.0f), 0.5f, 0.0f, 48.0f, "Blur {:.0f}",
                [weakSel](float v)
                {
                    if (auto t = weakSel.Lock())
                    {
                        t->InlineStyle.ShadowBlur = v;
                        if (v > 0.0f && !t->InlineStyle.ShadowColor)
                            t->InlineStyle.ShadowColor = UIColor{ 0.0f, 0.0f, 0.0f, 0.50f };
                    }
                })));
        }
        if (hasApp) m_InspectorList->AddChild(appSec);

        // --- 4. Transform (Noesis Studio Render Transform!) ---
        if (matchProp("Transform Translate Scale"))
        {
            auto xSec = MakeUI<UICollapsingHeader>("Transform", false);
            auto trRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            trRow->WidthMode = UISizeMode::Fill;
            auto tx = makeDrag(sel->RenderTransform.Translate.x, 1.0f, -1000.0f, 1000.0f, "X {:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Translate.x = v; });
            auto ty = makeDrag(sel->RenderTransform.Translate.y, 1.0f, -1000.0f, 1000.0f, "Y {:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Translate.y = v; });
            tx->WidthMode = UISizeMode::Fill; ty->WidthMode = UISizeMode::Fill;
            trRow->AddChild(tx); trRow->AddChild(ty);
            xSec->AddContent(makeRow("Translate", trRow));

            auto scRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            scRow->WidthMode = UISizeMode::Fill;
            auto sx = makeDrag(sel->RenderTransform.Scale.x, 0.02f, 0.1f, 4.0f, "X {:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Scale.x = v; });
            auto sy = makeDrag(sel->RenderTransform.Scale.y, 0.02f, 0.1f, 4.0f, "Y {:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Scale.y = v; });
            sx->WidthMode = UISizeMode::Fill; sy->WidthMode = UISizeMode::Fill;
            scRow->AddChild(sx); scRow->AddChild(sy);
            xSec->AddContent(makeRow("Scale", scRow));
            m_InspectorList->AddChild(xSec);
        }

        // --- 5. Styling ---
        if (matchProp("Classes Styling"))
        {
            auto stySec = MakeUI<UICollapsingHeader>("Styling", true);
            auto chips = MakeUI<UIWrapBox>(4.0f, 4.0f);
            chips->WidthMode = UISizeMode::Fill;
            for (const char* cls : { "primary", "danger", "success", "warning", "compact", "pill", "elevated", "glow" })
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

    void UIEditorWorkspace::RebuildDataPanel()
    {
        if (!m_DataList) return;
        m_DataList->ClearChildren();

        std::vector<std::string> keys;
        keys.reserve(m_DataContext.GetValues().size());
        for (const auto& [k, _] : m_DataContext.GetValues()) keys.push_back(k);
        std::sort(keys.begin(), keys.end());

        for (const std::string& k : keys)
        {
            auto row = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            row->WidthMode = UISizeMode::Fill;

            auto lbl = MakeUI<UILabel>(k, 12.5f);
            lbl->WidthMode = UISizeMode::Fixed;
            lbl->FixedSize = { 92.0f, 24.0f };
            lbl->VAlign = UIAlignment::Center;
            row->AddChild(lbl);

            auto valIn = MakeUI<UITextInput>(m_DataContext.Get(k), "value");
            valIn->WidthMode = UISizeMode::Fill;
            valIn->OnChanged = [this, key = k](const std::string& v)
            {
                m_DataContext.Set(key, v);
                ApplyDataContext();
            };
            row->AddChild(valIn);

            auto bindBtn = MakeUI<UIButton>("Bind", [this, key = k]()
            {
                Ref<UIElement> sel = m_Selected.Lock();
                if (!sel) return;
                if (sel->Name.empty())
                    sel->Name = std::string(UIRegistry::Get().GetTagName(*sel)) + "_" + std::to_string(sel->GetId() % 1000);
                std::string prop = "Text";
                if (dynamic_cast<UIProgressBar*>(sel.get())) prop = "Progress";
                else if (dynamic_cast<UISlider*>(sel.get())) prop = "Value";
                else if (dynamic_cast<UIToggleSwitch*>(sel.get()) || dynamic_cast<UICheckBox*>(sel.get())) prop = "Checked";
                m_DataContext.BindProperty(sel->Name, prop, key);
                ApplyDataContext();
                SetStatus("Bound " + sel->Name + "." + prop + " -> {Binding " + key + "}");
            });
            bindBtn->StyleClasses.push_back("compact");
            bindBtn->Tooltip = "Bind selected element's value to this key";
            row->AddChild(bindBtn);

            m_DataList->AddChild(row);
        }
    }

    void UIEditorWorkspace::RebuildResourcesPanel()
    {
        if (!m_ThemeList) return;
        m_ThemeList->ClearChildren();
        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        if (!ctx || !ctx->GetTheme()) return;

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

    void UIEditorWorkspace::AddWidgetToSelected(std::string_view tagName, UIElement* explicitTarget, const UIVec2* dropLayoutPos)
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

        UIElement* target = explicitTarget ? explicitTarget : m_Selected.Lock().get();
        if (!target) target = m_DocRoot.get();
        while (target && !IsContainerTag(UIRegistry::Get().GetTagName(*target)))
            target = target->GetParent();
        if (!target) target = m_DocRoot.get();

        if (dynamic_cast<UICanvas*>(target) != nullptr)
        {
            float ox = 40.0f, oy = 40.0f;
            if (dropLayoutPos)
            {
                ox = std::max(0.0f, std::round(dropLayoutPos->x - target->GetBounds().Min.x - 40.0f));
                oy = std::max(0.0f, std::round(dropLayoutPos->y - target->GetBounds().Min.y - 16.0f));
            }
            created->SetAnchorPreset(UIAnchorPreset::TopLeft, UIThickness{ ox, oy, 0.0f, 0.0f });
            if (created->WidthMode == UISizeMode::Fill) { created->WidthMode = UISizeMode::Fixed; created->FixedSize.x = 180.0f; }
            if (created->HeightMode == UISizeMode::Fill) { created->HeightMode = UISizeMode::Fixed; created->FixedSize.y = 40.0f; }
        }

        PushUndoSnapshot();
        target->AddChild(created);
        SelectElement(created.get());
        RefreshCodeView();
        SetStatus("Added <" + std::string(tagName) + ">");
    }

    void UIEditorWorkspace::ReparentElement(UIElement* dragged, UIElement* target)
    {
        if (!dragged || !target || dragged == target || dragged == m_DocRoot.get()) return;
        // Prevent parenting a node into its own descendant
        for (UIElement* p = target; p != nullptr; p = p->GetParent())
            if (p == dragged) return;
        UIElement* container = target;
        while (container && !IsContainerTag(UIRegistry::Get().GetTagName(*container)))
            container = container->GetParent();
        if (!container || container == dragged->GetParent()) return;

        Ref<UIElement> keep(dragged);
        if (UIElement* oldParent = dragged->GetParent())
        {
            PushUndoSnapshot();
            oldParent->RemoveChild(keep);
            container->AddChild(keep);
            SelectElement(keep.get());
            RefreshCodeView();
            SetStatus("Moved element to " + (container->Name.empty() ? std::string(UIRegistry::Get().GetTagName(*container)) : container->Name));
        }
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
        h(static_cast<uint8_t>(m_ViewMode), m_LightTheme, m_ArtboardSize.x, m_ArtboardSize.y, m_StageZoom,
          m_Storyboard.Playing, m_Storyboard.CurrentTime);
    }
}

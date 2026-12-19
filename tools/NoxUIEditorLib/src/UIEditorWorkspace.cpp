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
                   tag == "Canvas" || tag == "Overlay" || tag == "ScaleBox" || tag == "ScrollView" ||
                   tag == "WrapBox" || tag == "Panel"  || tag == "Box" || tag == "Element";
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
            ApplyAnimationValue(el, prop, val);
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
            case UIAnimProp::Rotation:   return el.RenderTransform.Rotation;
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

        // Interactive Noesis-style Animation Timeline canvas: tracks, time ruler, selectable/draggable diamond keyframes, orange playhead scrub.
        class TimelineCanvasWidget final : public UIElement
        {
        public:
            const std::type_info& StateHashClass() const override { return typeid(TimelineCanvasWidget); }
            UIStoryboard* Storyboard = nullptr;
            std::function<void(float)> OnScrub;
            std::function<void(int, int)> OnSelectKeyframe;
            int SelectedTrack = -1;
            int SelectedKey = -1;

            TimelineCanvasWidget(UIStoryboard* sb, std::function<void(float)> onScrub, std::function<void(int, int)> onSelectKf = {})
                : Storyboard(sb), OnScrub(std::move(onScrub)), OnSelectKeyframe(std::move(onSelectKf))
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
                const UIRect& b = GetBounds();
                const float trackX0 = b.Min.x + kLabelColW;
                const float trackW = std::max(40.0f, b.Max.x - trackX0 - 32.0f);
                const float dur = std::max(0.25f, Storyboard->Duration);

                // First check if user clicked a keyframe diamond (to select & drag-retime it!)
                if (e.Position.x >= trackX0 && e.Position.y >= b.Min.y + kRulerH)
                {
                    const int rowIdx = static_cast<int>((e.Position.y - (b.Min.y + kRulerH)) / kRowH);
                    if (rowIdx >= 0 && rowIdx < static_cast<int>(Storyboard->Tracks.size()))
                    {
                        const auto& kfs = Storyboard->Tracks[static_cast<size_t>(rowIdx)].Keyframes;
                        for (int ki = 0; ki < static_cast<int>(kfs.size()); ++ki)
                        {
                            const float kx = trackX0 + std::clamp(kfs[static_cast<size_t>(ki)].Time / dur, 0.0f, 1.0f) * trackW;
                            if (std::abs(e.Position.x - kx) <= 9.0f)
                            {
                                SelectedTrack = rowIdx;
                                SelectedKey = ki;
                                m_DraggingKf = true;
                                if (OnSelectKeyframe) OnSelectKeyframe(SelectedTrack, SelectedKey);
                                return true;
                            }
                        }
                    }
                }

                if (e.Position.x >= trackX0)
                {
                    m_Scrubbing = true;
                    ScrubToX(e.Position.x);
                    return true;
                }
                return false;
            }

            bool OnPointerMove(const UIPointerEvent& e) override
            {
                if (m_DraggingKf && Storyboard && SelectedTrack >= 0 && SelectedTrack < static_cast<int>(Storyboard->Tracks.size()))
                {
                    auto& kfs = Storyboard->Tracks[static_cast<size_t>(SelectedTrack)].Keyframes;
                    if (SelectedKey >= 0 && SelectedKey < static_cast<int>(kfs.size()))
                    {
                        const UIRect& b = GetBounds();
                        const float trackX0 = b.Min.x + kLabelColW;
                        const float trackW = std::max(40.0f, b.Max.x - trackX0 - 32.0f);
                        const float dur = std::max(0.25f, Storyboard->Duration);
                        const float t = std::clamp((e.Position.x - trackX0) / trackW, 0.0f, 1.0f) * dur;
                        kfs[static_cast<size_t>(SelectedKey)].Time = std::round(t * 20.0f) / 20.0f;
                        // Keep sorted while tracking moved keyframe
                        const float movedT = kfs[static_cast<size_t>(SelectedKey)].Time;
                        const float movedV = kfs[static_cast<size_t>(SelectedKey)].Value;
                        std::sort(kfs.begin(), kfs.end(), [](const UIKeyframe& a, const UIKeyframe& b) { return a.Time < b.Time; });
                        for (int i = 0; i < static_cast<int>(kfs.size()); ++i)
                        {
                            if (std::abs(kfs[static_cast<size_t>(i)].Time - movedT) < 1e-4f && std::abs(kfs[static_cast<size_t>(i)].Value - movedV) < 1e-4f)
                            {
                                SelectedKey = i;
                                break;
                            }
                        }
                        if (OnScrub) OnScrub(Storyboard->CurrentTime);
                        return true;
                    }
                }
                if (m_Scrubbing)
                {
                    ScrubToX(e.Position.x);
                    return true;
                }
                return false;
            }

            bool OnPointerUp(const UIPointerEvent&) override
            {
                if (m_DraggingKf) { m_DraggingKf = false; return true; }
                if (m_Scrubbing) { m_Scrubbing = false; return true; }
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

                dl.AddText(Storyboard->Name, nullptr, { b.Min.x + 10.0f, b.Min.y + 6.0f }, 16.0f, text);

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
                    dl.AddText(lbl, nullptr, { x + 4.0f, b.Min.y + 6.0f }, 15.0f, muted);
                }

                // Tracks + diamond keyframes
                float y = b.Min.y + kRulerH;
                if (Storyboard->Tracks.empty())
                {
                    dl.AddText("Select an element and click + Keyframe to animate.", nullptr,
                               { trackX0 + 14.0f, y + 14.0f }, 16.0f, muted);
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
                        dl.AddText(label, nullptr, { b.Min.x + 10.0f, y + 6.0f }, 15.5f, text);
                        dl.PopClipRect();

                        const float cy = (y + y1) * 0.5f;
                        // Connecting span bar between first and last keyframe
                        if (tr.Keyframes.size() >= 2)
                        {
                            const float xA = trackX0 + std::clamp(tr.Keyframes.front().Time / dur, 0.0f, 1.0f) * trackW;
                            const float xB = trackX0 + std::clamp(tr.Keyframes.back().Time / dur, 0.0f, 1.0f) * trackW;
                            IconRect(dl, { xA, cy - 2.0f }, { xB, cy + 2.0f }, { accent.r, accent.g, accent.b, 0.45f });
                        }
                        // Diamond keyframe markers (gold highlight on selected keyframe!)
                        for (size_t ki = 0; ki < tr.Keyframes.size(); ++ki)
                        {
                            const UIKeyframe& kf = tr.Keyframes[ki];
                            const float kx = trackX0 + std::clamp(kf.Time / dur, 0.0f, 1.0f) * trackW;
                            const bool selKf = (static_cast<int>(i) == SelectedTrack && static_cast<int>(ki) == SelectedKey);
                            DrawEditorIcon(dl, EditorIcon::Keyframe, { kx, cy }, selKf ? 13.5f : 11.0f,
                                selKf ? UIColor{ 1.0f, 0.78f, 0.22f, 1.0f } : accent);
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
                h(m_Scrubbing, m_DraggingKf, SelectedTrack, SelectedKey);
                if (Storyboard)
                {
                    h(Storyboard->Name, Storyboard->CurrentTime, Storyboard->Duration, Storyboard->Playing, Storyboard->AutoReverse, Storyboard->Tracks.size());
                    for (const auto& tr : Storyboard->Tracks)
                    {
                        h(tr.TargetName, static_cast<uint8_t>(tr.Property), tr.Keyframes.size());
                        for (const auto& kf : tr.Keyframes)
                            h(kf.Time, kf.Value, static_cast<uint8_t>(kf.Easing));
                    }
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

            static constexpr float kLabelColW = 220.0f;
            static constexpr float kRulerH = 30.0f;
            static constexpr float kRowH = 30.0f;
            bool m_Scrubbing = false;
            bool m_DraggingKf = false;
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
                if (!node || !node->IsPaintVisible() || node->Locked) return nullptr;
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
            // 0: 1:1 Hytale In-Game HUD (Real Zone 1 Emerald Grove world art + authentic top compass + quest tracker + interactive 9-slot pixel-art hotbar)
            R"NUI(
<Canvas Name="HytaleHUD" Bg="#0E1722" ClipChildren="true">
    <!-- Full-bleed Hytale Zone 1 Emerald Grove world backdrop -->
    <Image Name="WorldBackdrop" Src="assets/templates/hytale_world.jpg" Anchor="FullRect" Stretch="UniformToFill" />
    <Box Name="TopReadability" Anchor="TopWide" Height="96" Bg="#080D1466" BgBottom="#080D1400" />
    <Box Name="BottomReadability" Anchor="BottomWide" Height="142" Bg="#080D1400" BgBottom="#070B12C2" />

    <!-- Minimal crisp center aiming reticle (centered shadow!) -->
    <Box Name="ReticleH" Anchor="Center" Width="12" Height="2" Radius="1" Bg="#FFFFFFE0" ShadowColor="#000000CC" ShadowBlur="3" ShadowOffset="0, 0" />
    <Box Name="ReticleV" Anchor="Center" Width="2" Height="12" Radius="1" Bg="#FFFFFFE0" ShadowColor="#000000CC" ShadowBlur="3" ShadowOffset="0, 0" />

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

    <!-- Bottom-Center Authentic Hytale Vitals (directly above Hotbar) + Interactive 9-Slot Carved Hotbar -->
    <VStack Name="HotbarCluster" Anchor="BottomCenter" AnchorOffsets="0, 0, 0, 12" Spacing="6">
        <Label Name="ActiveItemLabel" Text="{Binding ActiveItem}" Font="Fantasy" FontSize="13.5" HAlign="Center" TextColor="#FCE8B2" ShadowColor="#000000EE" ShadowOffset="0, 1" />
        <!-- Health & Stamina Bars Spanning Above the Hotbar -->
        <HStack Name="VitalCard" Width="542" Spacing="10" HAlign="Center">
            <HStack Width="Fill" Padding="6, 3" Spacing="7" Bg="#141820DC" BorderColor="#7D643AB0" BorderThickness="1.2" Radius="4" ShadowColor="#000000A0" ShadowBlur="10" ShadowOffset="0, 3">
                <Icon Glyph="Heart" Size="16" Color="#F04458" VAlign="Center" />
                <ProgressBar Name="HpBar" Progress="{Binding Health}" Height="20" Bg="#1A0C10" BorderColor="#61222C" BorderThickness="1" Radius="3" FillColor="#EA3B4F" FillBottom="#9B1528" Text="{Binding HealthText}" Font="Bold" FontSize="12.5" TextColor="#FFFFFF" ShadowColor="#000000E0" ShadowOffset="0, 1" />
            </HStack>
            <HStack Width="Fill" Padding="6, 3" Spacing="7" Bg="#141820DC" BorderColor="#7D643AB0" BorderThickness="1.2" Radius="4" ShadowColor="#000000A0" ShadowBlur="10" ShadowOffset="0, 3">
                <Icon Glyph="Bolt" Size="16" Color="#F5B82E" VAlign="Center" />
                <ProgressBar Name="StaminaBar" Progress="{Binding Stamina}" Height="20" Bg="#19140A" BorderColor="#664B1C" BorderThickness="1" Radius="3" FillColor="#F2B830" FillBottom="#AD6E10" Text="{Binding StaminaText}" Font="Bold" FontSize="12.5" TextColor="#FFFDF5" ShadowColor="#000000E0" ShadowOffset="0, 1" />
            </HStack>
        </HStack>

        <!-- 9-Slot Hytale Hotbar (Click slots or press 1-9 in Play / Fullscreen mode!) -->
        <VStack Name="HotbarDock" Padding="7, 6" Spacing="5" Bg="#11161FE0" BgBottom="#0A0E15EB" BorderColor="#78623CA6" BorderThickness="1.5" Radius="6" ShadowColor="#000000CC" ShadowBlur="18" ShadowOffset="0, 5">
            <HStack Name="ActionBar" Spacing="5">
                <Overlay Name="Slot1" Interactive="true" HoverScale="1.06" HoverBorderColor="#F6CC5B" Width="54" Height="54" Bg="#2C2314EB" BgBottom="#17120AF2" BorderColor="#F6CC5B" BorderThickness="2.2" Radius="4" ShadowColor="#F6CC5B80" ShadowBlur="12" ShadowOffset="0, 0">
                    <Image Src="assets/templates/item_sword.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="1" Font="Bold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#FFE69E" ShadowColor="#000000E0" ShadowOffset="0, 1" />
                    <Box Height="3" Width="40" HAlign="Center" VAlign="End" Margin="0, 0, 0, 3" Radius="1" Bg="#4ADE80" />
                </Overlay>
                <Overlay Name="Slot2" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_bow.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="2" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Box Height="3" Width="32" HAlign="Start" VAlign="End" Margin="6, 0, 0, 3" Radius="1" Bg="#4ADE80" />
                </Overlay>
                <Overlay Name="Slot3" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_pickaxe.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="3" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Box Height="3" Width="26" HAlign="Start" VAlign="End" Margin="6, 0, 0, 3" Radius="1" Bg="#FACC15" />
                </Overlay>
                <Overlay Name="Slot4" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_staff.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="4" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                </Overlay>
                <Overlay Name="Slot5" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_shield.png" Width="36" Height="36" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="5" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                </Overlay>
                <Overlay Name="Slot6" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_potion.png" Width="34" Height="34" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="6" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Label Text="4" Font="Bold" FontSize="12" HAlign="End" VAlign="End" Margin="0, 0, 4, 2" TextColor="#FFFFFF" ShadowColor="#000000F0" ShadowOffset="1, 1" />
                </Overlay>
                <Overlay Name="Slot7" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_food.png" Width="34" Height="34" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="7" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Label Text="8" Font="Bold" FontSize="12" HAlign="End" VAlign="End" Margin="0, 0, 4, 2" TextColor="#FFFFFF" ShadowColor="#000000F0" ShadowOffset="1, 1" />
                </Overlay>
                <Overlay Name="Slot8" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
                    <Image Src="assets/templates/item_torch.png" Width="34" Height="34" Stretch="Uniform" HAlign="Center" VAlign="Center" />
                    <Label Text="8" Font="SemiBold" FontSize="11" HAlign="Start" VAlign="Start" Margin="4, 1, 0, 0" TextColor="#99AABF" />
                    <Label Text="24" Font="Bold" FontSize="12" HAlign="End" VAlign="End" Margin="0, 0, 4, 2" TextColor="#FFFFFF" ShadowColor="#000000F0" ShadowOffset="1, 1" />
                </Overlay>
                <Overlay Name="Slot9" Interactive="true" HoverScale="1.06" HoverBorderColor="#D8B666" Width="54" Height="54" Bg="#161C26DF" BgBottom="#0E121AE8" BorderColor="#4E5B6E" BorderThickness="1.3" Radius="4">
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
            // 1: 1:1 Official Minecraft: Java Edition PC Launcher (Interactive sidebar edition switching + live Hero Key Art swap + animated PLAY launch progress!)
            R"NUI(
<DockPanel Name="MinecraftLauncher" Bg="#1D1E1E" Spacing="0" Padding="0">
    <!-- Authentic Left Navigation Sidebar (#1D1E1E) -->
    <VStack Name="LauncherSidebar" Dock="Left" Width="188" Bg="#1D1E1E" BorderColor="#101112" BorderThickness="1" Padding="0, 10, 0, 8" Spacing="2">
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
        <HStack Name="NavNews" Interactive="true" HoverBg="#26282B" Padding="0, 0, 10, 0" Spacing="0" Bg="#1D1E1E">
            <Box Name="NavNewsBar" Width="4" Height="38" Bg="#00000000" />
            <HStack Padding="10, 7" Spacing="10" Width="Fill">
                <Path Data="M 4 5 H 20 V 19 H 4 Z M 7 9 H 17 M 7 13 H 14" ViewBox="0, 0, 24, 24" Size="18" Stroke="#B8BDC4" StrokeWidth="1.8" VAlign="Center" />
                <Label Text="News" Font="SemiBold" FontSize="13.5" TextColor="#D0D4DA" VAlign="Center" />
            </HStack>
        </HStack>

        <!-- ACTIVE: Minecraft: Java Edition -->
        <HStack Name="NavJava" Interactive="true" HoverBg="#313336" Padding="0, 0, 10, 0" Spacing="0" Bg="#2B2D2F">
            <Box Name="NavJavaBar" Width="4" Height="46" Bg="#00A854" />
            <HStack Padding="10, 7" Spacing="10" Width="Fill">
                <Image Src="assets/templates/mc_grass.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
                <VStack Spacing="0" VAlign="Center">
                    <Label Text="MINECRAFT:" Font="Bold" FontSize="10.5" TextColor="#D8DCE0" />
                    <Label Text="Java Edition" Font="Bold" FontSize="13.5" TextColor="#FFFFFF" />
                </VStack>
            </HStack>
        </HStack>

        <!-- Minecraft for Windows -->
        <HStack Name="NavWindows" Interactive="true" HoverBg="#26282B" Padding="0, 0, 10, 0" Spacing="0" Bg="#1D1E1E">
            <Box Name="NavWindowsBar" Width="4" Height="46" Bg="#00000000" />
            <HStack Padding="10, 7" Spacing="10" Width="Fill">
                <Image Src="assets/templates/mc_bedrock.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
                <VStack Spacing="0" VAlign="Center">
                    <Label Text="MINECRAFT" Font="SemiBold" FontSize="10.5" TextColor="#9DA2A8" />
                    <Label Text="for Windows" Font="SemiBold" FontSize="13" TextColor="#C5C9CF" />
                </VStack>
            </HStack>
        </HStack>

        <!-- Minecraft Dungeons -->
        <HStack Name="NavDungeons" Interactive="true" HoverBg="#26282B" Padding="0, 0, 10, 0" Spacing="0" Bg="#1D1E1E">
            <Box Name="NavDungeonsBar" Width="4" Height="46" Bg="#00000000" />
            <HStack Padding="10, 7" Spacing="10" Width="Fill">
                <Image Src="assets/templates/mc_dungeons.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
                <VStack Spacing="0" VAlign="Center">
                    <Label Text="MINECRAFT" Font="SemiBold" FontSize="10.5" TextColor="#9DA2A8" />
                    <Label Text="Dungeons" Font="SemiBold" FontSize="13" TextColor="#C5C9CF" />
                </VStack>
            </HStack>
        </HStack>

        <!-- Minecraft Legends -->
        <HStack Name="NavLegends" Interactive="true" HoverBg="#26282B" Padding="0, 0, 10, 0" Spacing="0" Bg="#1D1E1E">
            <Box Name="NavLegendsBar" Width="4" Height="46" Bg="#00000000" />
            <HStack Padding="10, 7" Spacing="10" Width="Fill">
                <Image Src="assets/templates/mc_legends.png" Width="24" Height="24" Stretch="Fill" VAlign="Center" />
                <VStack Spacing="0" VAlign="Center">
                    <Label Text="MINECRAFT" Font="SemiBold" FontSize="10.5" TextColor="#9DA2A8" />
                    <Label Text="Legends" Font="SemiBold" FontSize="13" TextColor="#C5C9CF" />
                </VStack>
            </HStack>
        </HStack>

        <Spacer />
        <Box Height="1" Bg="#2E3033" Margin="0, 4, 0, 4" />
        <HStack Name="NavSettings" Interactive="true" HoverBg="#26282B" Padding="14, 6" Spacing="10" Bg="#1D1E1E">
            <Path Data="M 12 8 L 15 9 L 16 12 L 15 15 L 12 16 L 9 15 L 8 12 L 9 9 Z M 12 3 V 6 M 12 18 V 21 M 3 12 H 6 M 18 12 H 21 M 6 6 L 8 8 M 16 16 L 18 18 M 18 6 L 16 8 M 8 16 L 6 18" ViewBox="0, 0, 24, 24" Size="18" Stroke="#B8BDC4" StrokeWidth="1.9" VAlign="Center" />
            <Label Text="Settings" Font="SemiBold" FontSize="13.5" TextColor="#D0D4DA" VAlign="Center" />
        </HStack>
    </VStack>

    <!-- Main Content Column -->
    <DockPanel Spacing="0" Padding="0">
        <!-- Top Game Title + Interactive Sub-Tabs Bar (#262626) -->
        <VStack Name="TopNavBar" Dock="Top" Bg="#262626" BorderColor="#141516" BorderThickness="1" Padding="18, 9, 18, 0" Spacing="5">
            <Label Name="TopGameTitle" Text="MINECRAFT: JAVA EDITION" Font="Bold" FontSize="12.5" TextColor="#FFFFFF" />
            <HStack Spacing="20">
                <VStack Name="TabPlay" Interactive="true" Spacing="5">
                    <Label Name="TabPlayLbl" Text="Play" Font="Bold" FontSize="14.5" TextColor="#FFFFFF" />
                    <Box Name="TabPlayLine" Height="3" Bg="#00A854" />
                </VStack>
                <VStack Name="TabInst" Interactive="true" Spacing="5">
                    <Label Name="TabInstLbl" Text="Installations" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" />
                    <Box Name="TabInstLine" Height="3" Bg="#00000000" />
                </VStack>
                <VStack Name="TabRealms" Interactive="true" Spacing="5">
                    <Label Name="TabRealmsLbl" Text="Realms" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" />
                    <Box Name="TabRealmsLine" Height="3" Bg="#00000000" />
                </VStack>
                <VStack Name="TabSkins" Interactive="true" Spacing="5">
                    <Label Name="TabSkinsLbl" Text="Skins" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" />
                    <Box Name="TabSkinsLine" Height="3" Bg="#00000000" />
                </VStack>
                <VStack Name="TabNotes" Interactive="true" Spacing="5">
                    <Label Name="TabNotesLbl" Text="Patch Notes" Font="SemiBold" FontSize="14.5" TextColor="#B3B7BD" />
                    <Box Name="TabNotesLine" Height="3" Bg="#00000000" />
                </VStack>
            </HStack>
        </VStack>

        <!-- Hero Key Art Stage (Dual-layer smooth crossfade!) + Live Launch Progress + Bottom Launch Bar + Protruding Emerald PLAY Button -->
        <Canvas Name="HeroStage" ClipChildren="true">
            <Image Name="HeroArtBack" Src="assets/templates/minecraft_keyart.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Image Name="HeroArt" Src="assets/templates/minecraft_keyart.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Box Name="HeroTopShade" Anchor="TopWide" Height="88" Bg="#00000044" BgBottom="#00000000" />
            <Box Name="HeroBotShade" Anchor="BottomWide" Height="150" Bg="#00000000" BgBottom="#000000B0" />

            <!-- Iconic Centered Pixel-Block MINECRAFT Logo -->
            <VStack Name="TitleBanner" Anchor="TopCenter" AnchorOffsets="0, 26, 0, 0" Spacing="4">
                <Label Name="LogoTitle" Text="MINECRAFT" Font="Pixel" FontSize="38" HAlign="Center" TextColor="#F4F6F9" ShadowColor="#121418F5" ShadowOffset="3, 5" />
                <HStack HAlign="Center" Padding="10, 3" Bg="#1A1C20E6" BorderColor="#68707A" BorderThickness="1.5" Radius="2" ShadowColor="#000000B0" ShadowBlur="10" ShadowOffset="0, 2">
                    <Label Name="LogoSub" Text="JAVA EDITION" Font="Pixel" FontSize="12" TextColor="#F3F5F8" ShadowColor="#000000D0" ShadowOffset="1, 2" />
                </HStack>
            </VStack>

            <!-- Live Launch Progress Bar (appears along LaunchBar top edge when PLAY is pressed) -->
            <ProgressBar Name="LaunchProgress" Anchor="BottomWide" AnchorOffsets="0, 0, 0, 64" Height="5" Progress="0.0" Visibility="Collapsed" Bg="#111315" BorderThickness="0" Radius="0" FillColor="#00C462" FillBottom="#008542" ShowPercent="false" />

            <!-- Dark Launcher Bottom Bar (#1D1E1E) -->
            <HStack Name="LaunchBar" Anchor="BottomWide" Height="64" Bg="#1D1E1EF8" BorderColor="#303236" BorderThickness="1" Padding="16, 0" Spacing="10">
                <HStack Name="VersionSelector" Interactive="true" HoverBg="#292B2E" Padding="8, 6" Radius="3" Spacing="9" VAlign="Center" Bg="#1D1E1E">
                    <Image Name="VersionIcon" Src="assets/templates/mc_grass.png" Width="28" Height="28" Stretch="Fill" VAlign="Center" />
                    <VStack Spacing="0" VAlign="Center">
                        <Label Name="VersionName" Text="{Binding VersionName}" Font="Bold" FontSize="14" TextColor="#FFFFFF" />
                        <Label Name="VersionNumber" Text="{Binding VersionNumber}" Font="Regular" FontSize="12.5" TextColor="#A9AEB5" />
                    </VStack>
                </HStack>
                <Spacer />
                <Button Name="CycleBgBtn" Text="NEXT ART" Font="Bold" Height="26" Bg="#282B2F" HoverBg="#35393E" PressBg="#1F2225" BorderColor="#3E434A" BorderThickness="1" Radius="2" FontSize="11" TextColor="#D8DCE2" VAlign="Center" />
                <Label Name="FooterPlayer" Text="{Binding AccountName}" Font="SemiBold" FontSize="13.5" TextColor="#C5C9CF" VAlign="Center" />
            </HStack>

            <!-- Iconic Raised 3D-Beveled Emerald Green PLAY Button (Protruding Above Launch Bar!) -->
            <VStack Name="PlayBtnFrame" Anchor="BottomCenter" AnchorOffsets="0, 0, 0, 14" Padding="2" Spacing="0" Bg="#090A0B" Radius="2" ShadowColor="#000000CC" ShadowBlur="20" ShadowOffset="0, 6">
                <Box Height="3" Bg="#3AE86B" />
                <Button Name="PlayBtn" Text="PLAY" Width="196" Height="48" Font="Pixel" FontSize="22" Bg="#008542" BgBottom="#007339" HoverBg="#009E4E" PressBg="#006633" BorderColor="#008542" BorderThickness="0" Radius="0" TextColor="#FFFFFF" />
                <Box Height="4" Bg="#004D26" />
            </VStack>
        </Canvas>
    </DockPanel>
</DockPanel>
)NUI",
            // 2: Upgraded Original "Ombras Select" Dark Fantasy Character Select (Uses our original assets + Vignette, Screen Portrait Glow, TextGlow, Multiply Film Grain, Ambient Mist!)
            R"NUI(
<Canvas Name="OmbrasScreen" Bg="#090B12" ClipChildren="true">
    <Image Name="CathedralBackdrop" Src="assets/templates/fantasy_backdrop.jpg" Anchor="FullRect" Stretch="UniformToFill" />
    <Video Name="AmbientMist" Src="" Anchor="FullRect" BlendMode="Additive" Tint="#6A78A866" Playing="false" HitTest="None" />
    <Box Name="BackdropTint" Anchor="FullRect" Bg="#0B0F1A48" BgBottom="#070912B4" HitTest="None" />
    <Box Name="SceneVignette" Anchor="FullRect" DrawBackground="false" VignetteStrength="56" VignetteSize="0.26" VignetteColor="#05060CE8" HitTest="None" />

    <!-- Top Sculpted Title + Divider Line -->
    <VStack Name="Header" Anchor="TopWide" AnchorOffsets="24, 16, 24, 0" Spacing="8">
        <HStack>
            <Box Padding="10, 2" Bg="#262838CC" Radius="1">
                <Label Name="Title" Text="{Binding ScreenTitle}" Font="Fantasy" FontSize="26" TextColor="#E6ECF8" TextGlowColor="#8794B8CC" TextGlowBlur="10" VAlign="Center" />
            </Box>
            <Spacer />
            <HStack Spacing="8" VAlign="Center">
                <Label Name="UserHandle" Text="{Binding Username}" Font="SemiBold" FontSize="14.5" TextColor="#9BA6C4" TextGlowColor="#6B78A099" TextGlowBlur="6" VAlign="Center" />
                <Path Data="M 12 2 L 21 12 L 12 22 L 3 12 Z M 12 6 L 17 12 L 12 18 L 7 12 Z" ViewBox="0, 0, 24, 24" Size="18" Fill="#9BA6C4" Stroke="#DCE5F8" StrokeWidth="0.8" VAlign="Center" />
            </HStack>
        </HStack>
        <Box Height="1.5" Bg="#8B96B888" />
    </VStack>

    <!-- 4 Interactive Atmospheric Vertical Portrait Cards (Click any card in Start / Fullscreen!) -->
    <HStack Name="CardGallery" Anchor="Center" AnchorOffsets="0, 8, 0, 0" Spacing="14">
        <Overlay Name="Card1" Interactive="true" HoverScale="1.045" HoverBorderColor="#DCEBFC" Width="156" Height="286" Bg="#101420" BorderColor="#9AB4D4" BorderThickness="2" Radius="2" ShadowColor="#000000CC" ShadowBlur="22" ShadowOffset="0, 8" ClipChildren="true">
            <Image Name="Card1Img" Src="assets/templates/ombras_1.jpg" Anchor="FullRect" Stretch="UniformToFill" />
            <Image Src="assets/templates/ombras_1.jpg" Anchor="FullRect" Stretch="UniformToFill" BlurRadius="36" Opacity="0.28" BlendMode="Screen" HitTest="None" />
            <Box Anchor="FullRect" DrawBackground="false" VignetteStrength="24" VignetteSize="0.30" VignetteColor="#070910CC" HitTest="None" />
            <Box VAlign="End" Height="112" Bg="#0A0E1800" BgBottom="#070910F4" HitTest="None" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5" HitTest="None">
                <Label Name="Card1Title" Text="despair" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#EDF3FC" TextGlowColor="#8DA6D4CC" TextGlowBlur="9" />
                <Box Name="Card1Div" Height="1.5" Bg="#9AB4D488" />
                <Label Name="Card1Num" Text="(01)" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#9EB4CE" />
            </VStack>
        </Overlay>
        <Overlay Name="Card2" Interactive="true" HoverScale="1.045" HoverBorderColor="#DCEBFC" Width="156" Height="286" Bg="#101420" BorderColor="#46526EB8" BorderThickness="1.5" Radius="2" ShadowColor="#000000B0" ShadowBlur="18" ShadowOffset="0, 6" ClipChildren="true">
            <Image Name="Card2Img" Src="assets/templates/ombras_2.jpg" Tint="#B4BECA" Anchor="FullRect" Stretch="UniformToFill" />
            <Image Src="assets/templates/ombras_2.jpg" Anchor="FullRect" Stretch="UniformToFill" BlurRadius="36" Opacity="0.22" BlendMode="Screen" HitTest="None" />
            <Box Anchor="FullRect" DrawBackground="false" VignetteStrength="24" VignetteSize="0.30" VignetteColor="#070910CC" HitTest="None" />
            <Box VAlign="End" Height="112" Bg="#0A0E1800" BgBottom="#070910F4" HitTest="None" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5" HitTest="None">
                <Label Name="Card2Title" Text="fear" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#C2CCE0" TextGlowColor="#7A8AB8AA" TextGlowBlur="8" />
                <Box Name="Card2Div" Height="1.5" Bg="#64748E55" />
                <Label Name="Card2Num" Text="(02)" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#7A88A2" />
            </VStack>
        </Overlay>
        <Overlay Name="Card3" Interactive="true" HoverScale="1.045" HoverBorderColor="#DCEBFC" Width="156" Height="286" Bg="#101420" BorderColor="#46526EB8" BorderThickness="1.5" Radius="2" ShadowColor="#000000B0" ShadowBlur="18" ShadowOffset="0, 6" ClipChildren="true">
            <Image Name="Card3Img" Src="assets/templates/ombras_3.jpg" Tint="#B4BECA" Anchor="FullRect" Stretch="UniformToFill" />
            <Image Src="assets/templates/ombras_3.jpg" Anchor="FullRect" Stretch="UniformToFill" BlurRadius="36" Opacity="0.22" BlendMode="Screen" HitTest="None" />
            <Box Anchor="FullRect" DrawBackground="false" VignetteStrength="24" VignetteSize="0.30" VignetteColor="#070910CC" HitTest="None" />
            <Box VAlign="End" Height="112" Bg="#0A0E1800" BgBottom="#070910F4" HitTest="None" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5" HitTest="None">
                <Label Name="Card3Title" Text="regret" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#C2CCE0" TextGlowColor="#7A8AB8AA" TextGlowBlur="8" />
                <Box Name="Card3Div" Height="1.5" Bg="#64748E55" />
                <Label Name="Card3Num" Text="(03)" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#7A88A2" />
            </VStack>
        </Overlay>
        <Overlay Name="Card4" Interactive="true" HoverScale="1.045" HoverBorderColor="#DCEBFC" Width="156" Height="286" Bg="#101420" BorderColor="#46526EB8" BorderThickness="1.5" Radius="2" ShadowColor="#000000B0" ShadowBlur="18" ShadowOffset="0, 6" ClipChildren="true">
            <Image Name="Card4Img" Src="assets/templates/ombras_4.jpg" Tint="#B4BECA" Anchor="FullRect" Stretch="UniformToFill" />
            <Image Src="assets/templates/ombras_4.jpg" Anchor="FullRect" Stretch="UniformToFill" BlurRadius="36" Opacity="0.22" BlendMode="Screen" HitTest="None" />
            <Box Anchor="FullRect" DrawBackground="false" VignetteStrength="24" VignetteSize="0.30" VignetteColor="#070910CC" HitTest="None" />
            <Box VAlign="End" Height="112" Bg="#0A0E1800" BgBottom="#070910F4" HitTest="None" />
            <VStack VAlign="End" Padding="12, 10" Spacing="5" HitTest="None">
                <Label Name="Card4Title" Text="greed" Font="Fantasy" FontSize="19" HAlign="Center" TextColor="#C2CCE0" TextGlowColor="#7A8AB8AA" TextGlowBlur="8" />
                <Box Name="Card4Div" Height="1.5" Bg="#64748E55" />
                <Label Name="Card4Num" Text="(04)" Font="SemiBold" FontSize="12" HAlign="Center" TextColor="#7A88A2" />
            </VStack>
        </Overlay>
    </HStack>

    <!-- Bottom Action Strip -->
    <HStack Name="FooterBar" Anchor="BottomWide" AnchorOffsets="24, 0, 24, 16">
        <VStack Spacing="1" VAlign="Center">
            <Label Name="SelectedClass" Text="{Binding SelectedClass}" Font="Fantasy" FontSize="14.5" TextColor="#DCE5F2" TextGlowColor="#7A8AB888" TextGlowBlur="6" />
            <Label Name="SelectedLore" Text="{Binding SelectedLore}" Font="Regular" FontSize="12.5" TextColor="#8999AD" />
        </VStack>
        <Spacer />
        <Button Name="EnterBtn" Text="ENTER SANCTUM" Font="Fantasy" FontSize="14" Height="36" Bg="#1C2736E6" BgBottom="#111924F2" HoverBg="#283A52F0" PressBg="#121A26F5" BorderColor="#9AB4D4" HoverBorderColor="#DCEBFC" BorderThickness="1.2" Radius="3" TextColor="#EDF3FA" ShadowColor="#7AA6D644" ShadowBlur="12" ShadowOffset="0, 0" VAlign="Center" />
    </HStack>

    <!-- Subtle Multiply Film Grain Finish -->
    <Box Name="OmbrasGrain" Anchor="FullRect" DrawBackground="false" NoiseAmount="0.35" NoiseMonochromatic="true" BlendMode="Multiply" Opacity="0.12" HitTest="None" />
</Canvas>
)NUI",
            // 3: Modern Editorial AAA Game Settings (Matte Obsidian + Single Tactical Coral Accent + Custom Architectural Square ON/OFF Toggles & Vertical Blade Sliders + Live Multi-Page Navigation!)
            R"NUI(
<DockPanel Name="SettingsScreen" Bg="#0D0F13" BgBottom="#101319" Padding="0" Spacing="0">
    <!-- Clean Architectural Top Header (Zero Off-Center Glows) -->
    <HStack Name="Header" Dock="Top" Height="52" Padding="18, 0" Spacing="12" Bg="#13161C" BorderColor="#222732" BorderThickness="1">
        <Box Width="3" Height="22" Radius="1" Bg="#FF4655" VAlign="Center" />
        <Label Name="Title" Text="{Binding ScreenTitle}" Font="Bold" FontSize="16.5" TextColor="#F4F6FA" VAlign="Center" />
        <Badge Name="VersionBadge" Text="{Binding Version}" Font="Bold" Color="#222733" TextColor="#9EA7B8" FontSize="11" VAlign="Center" />
        <Spacer />
        <HStack Padding="10, 5" Spacing="7" Bg="#0E1015" BorderColor="#252A36" BorderThickness="1" Radius="2" VAlign="Center">
            <Box Width="6" Height="6" Radius="3" Bg="#22C55E" VAlign="Center" />
            <Label Name="PerfReadout" Text="144 FPS  |  6.8 MS" Font="SemiBold" FontSize="12" TextColor="#C7CFDC" VAlign="Center" />
        </HStack>
        <Button Name="ApplyBtn" Text="APPLY CHANGES" Font="Bold" Height="30" Bg="#FF4655" HoverBg="#FF5C6A" PressBg="#D93241" BorderColor="#FF4655" BorderThickness="0" Radius="2" FontSize="12" TextColor="#FFFFFF" VAlign="Center" />
    </HStack>

    <!-- Matte Left Category Navigation Rail (Interactive Live Page Switching!) -->
    <VStack Name="CategoryRail" Dock="Left" Width="176" Padding="0, 12, 0, 12" Spacing="2" Bg="#11141A" BorderColor="#202530" BorderThickness="1">
        <Label Text="CONFIGURATION" Font="Bold" FontSize="11" TextColor="#677080" Margin="16, 2, 0, 8" />

        <HStack Name="NavVideo" Interactive="true" HoverBg="#1B2029" Height="38" Padding="0, 0, 12, 0" Spacing="0" Bg="#191E27">
            <Box Name="NavVideoBar" Width="3" Height="38" Bg="#FF4655" />
            <HStack Padding="13, 0" Spacing="10" Width="Fill">
                <Icon Name="NavVideoIcon" Glyph="Monitor" Size="15" Color="#FF4655" VAlign="Center" />
                <Label Name="NavVideoLbl" Text="VIDEO" Font="Bold" FontSize="13" TextColor="#F6F7FA" VAlign="Center" />
            </HStack>
        </HStack>

        <HStack Name="NavAudio" Interactive="true" HoverBg="#1B2029" Height="38" Padding="0, 0, 12, 0" Spacing="0" Bg="#11141A">
            <Box Name="NavAudioBar" Width="3" Height="38" Bg="#00000000" />
            <HStack Padding="13, 0" Spacing="10" Width="Fill">
                <Icon Name="NavAudioIcon" Glyph="Speaker" Size="15" Color="#7D8696" VAlign="Center" />
                <Label Name="NavAudioLbl" Text="AUDIO" Font="SemiBold" FontSize="13" TextColor="#9AA3B3" VAlign="Center" />
            </HStack>
        </HStack>

        <HStack Name="NavControls" Interactive="true" HoverBg="#1B2029" Height="38" Padding="0, 0, 12, 0" Spacing="0" Bg="#11141A">
            <Box Name="NavControlsBar" Width="3" Height="38" Bg="#00000000" />
            <HStack Padding="13, 0" Spacing="10" Width="Fill">
                <Icon Name="NavControlsIcon" Glyph="Gamepad" Size="15" Color="#7D8696" VAlign="Center" />
                <Label Name="NavControlsLbl" Text="CONTROLS" Font="SemiBold" FontSize="13" TextColor="#9AA3B3" VAlign="Center" />
            </HStack>
        </HStack>

        <HStack Name="NavInterface" Interactive="true" HoverBg="#1B2029" Height="38" Padding="0, 0, 12, 0" Spacing="0" Bg="#11141A">
            <Box Name="NavInterfaceBar" Width="3" Height="38" Bg="#00000000" />
            <HStack Padding="13, 0" Spacing="10" Width="Fill">
                <Icon Name="NavInterfaceIcon" Glyph="Star" Size="15" Color="#7D8696" VAlign="Center" />
                <Label Name="NavInterfaceLbl" Text="INTERFACE" Font="SemiBold" FontSize="13" TextColor="#9AA3B3" VAlign="Center" />
            </HStack>
        </HStack>

        <Spacer />

        <!-- Clean GPU Memory Meter -->
        <VStack Margin="12, 0, 12, 0" Padding="10, 8" Spacing="6" Bg="#0C0E12" BorderColor="#222733" BorderThickness="1" Radius="2">
            <HStack>
                <Label Text="VRAM" Font="Bold" FontSize="11" TextColor="#7A8394" />
                <Spacer />
                <Label Name="VramText" Text="4.6 / 8.0 GB" Font="SemiBold" FontSize="11.5" TextColor="#E6E9EF" />
            </HStack>
            <ProgressBar Name="VramBar" Progress="0.58" Height="5" Bg="#1C2029" BorderColor="#262C38" BorderThickness="1" Radius="1" FillColor="#FF4655" FillBottom="#D93241" ShowPercent="false" />
        </VStack>
    </VStack>

    <!-- Main Settings Content Area -->
    <VStack Name="ControlsGrid" Padding="16, 13" Spacing="10">
        <!-- PAGE 0: VIDEO (Default Visible) -->
        <VStack Name="PageVideo" Spacing="10" Width="Fill" Height="Fill">
            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <HStack Spacing="8">
                    <Label Text="DISPLAY &amp; RENDERING" Font="Bold" FontSize="11.5" TextColor="#FF4655" VAlign="Center" />
                    <Spacer />
                    <Label Name="ActivePresetLabel" Text="PRESET  //  ULTRA" Font="Bold" FontSize="11.5" TextColor="#9DA6B6" VAlign="Center" />
                </HStack>
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="9" AutoFlow="true">
                    <Label Text="Render Scale" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ProgressBar Name="QualityBar" Progress="{Binding Quality}" Height="22" Bg="#0E1117" BorderColor="#282F3D" BorderThickness="1" Radius="2" FillColor="#FF4655" FillBottom="#D93241" Text="100%  |  2560 x 1440" Font="Bold" TextColor="#FFFFFF" FontSize="12" />
                    <Label Text="Field of View" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="FovSlider" Value="103" Min="70" Max="120" Accent="#FF4655" TrackColor="#1E232E" ThumbColor="#F6F7FA" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.0f} deg" Font="SemiBold" TextColor="#E6E9EF" />
                    <Label Text="Sharpness" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="SharpSlider" Value="0.65" Min="0" Max="1" Accent="#F6F7FA" TrackColor="#1E232E" ThumbColor="#FF4655" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.2f}" Font="SemiBold" TextColor="#E6E9EF" />
                </Grid>
            </VStack>

            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <Label Text="GRAPHICS PIPELINE" Font="Bold" FontSize="11.5" TextColor="#8E97A8" />
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="9" AutoFlow="true">
                    <Label Text="Volumetric Bloom" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="BloomToggle" Checked="true" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="High Dynamic Range" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                    <Label Text="Low Latency" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="ReflexToggle" Checked="true" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="NVIDIA Reflex + Boost" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                    <Label Text="Ray Traced GI" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="RtToggle" Checked="false" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="Hardware RT Reflections" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                </Grid>
            </VStack>
        </VStack>

        <!-- PAGE 1: AUDIO -->
        <VStack Name="PageAudio" Visibility="Collapsed" Spacing="10" Width="Fill" Height="Fill">
            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <Label Text="AUDIO MIXER" Font="Bold" FontSize="11.5" TextColor="#FF4655" />
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="10" AutoFlow="true">
                    <Label Text="Master Volume" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="VolumeSlider" Value="{Binding Volume}" Accent="#FF4655" TrackColor="#1E232E" ThumbColor="#F6F7FA" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.2f}" Font="SemiBold" TextColor="#E6E9EF" />
                    <Label Text="Sound Effects" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="SfxSlider" Value="0.85" Accent="#F6F7FA" TrackColor="#1E232E" ThumbColor="#FF4655" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.2f}" Font="SemiBold" TextColor="#E6E9EF" />
                    <Label Text="Music Level" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="MusicSlider" Value="0.52" Accent="#F6F7FA" TrackColor="#1E232E" ThumbColor="#FF4655" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.2f}" Font="SemiBold" TextColor="#E6E9EF" />
                </Grid>
            </VStack>
            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <Label Text="SPATIAL &amp; COMMUNICATIONS" Font="Bold" FontSize="11.5" TextColor="#8E97A8" />
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="9" AutoFlow="true">
                    <Label Text="Spatial Audio" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="SpatialToggle" Checked="true" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="3D HRTF Headphones" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                    <Label Text="Voice Input" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="PttToggle" Checked="true" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="Push-to-Talk [V]" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                </Grid>
            </VStack>
        </VStack>

        <!-- PAGE 2: CONTROLS -->
        <VStack Name="PageControls" Visibility="Collapsed" Spacing="10" Width="Fill" Height="Fill">
            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <Label Text="AIM &amp; SENSITIVITY" Font="Bold" FontSize="11.5" TextColor="#FF4655" />
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="10" AutoFlow="true">
                    <Label Text="Mouse Sensitivity" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="SensSlider" Value="0.48" Min="0.1" Max="2.0" Accent="#FF4655" TrackColor="#1E232E" ThumbColor="#F6F7FA" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.2f}" Font="SemiBold" TextColor="#E6E9EF" />
                    <Label Text="ADS Multiplier" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="AdsSlider" Value="0.80" Min="0.2" Max="1.5" Accent="#F6F7FA" TrackColor="#1E232E" ThumbColor="#FF4655" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.2f}x" Font="SemiBold" TextColor="#E6E9EF" />
                </Grid>
            </VStack>
            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <Label Text="INPUT HARDWARE" Font="Bold" FontSize="11.5" TextColor="#8E97A8" />
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="9" AutoFlow="true">
                    <Label Text="Raw Input Buffer" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="RawInputToggle" Checked="true" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="Direct 8000 Hz Polling" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                    <Label Text="Invert Y Axis" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="InvertYToggle" Checked="false" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="Flight Pitch Controls" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                </Grid>
            </VStack>
        </VStack>

        <!-- PAGE 3: INTERFACE -->
        <VStack Name="PageInterface" Visibility="Collapsed" Spacing="10" Width="Fill" Height="Fill">
            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <Label Text="OPERATOR IDENTITY &amp; HUD" Font="Bold" FontSize="11.5" TextColor="#FF4655" />
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="10" AutoFlow="true">
                    <Label Text="Player Callsign" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <TextInput Name="PlayerName" Text="{Binding PlayerName}" Placeholder="Enter callsign..." Bg="#0E1117" BorderColor="#282F3D" Radius="2" TextColor="#F4F6FA" />
                    <Label Text="HUD Scale" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <Slider Name="HudScaleSlider" Value="1.00" Min="0.75" Max="1.25" Accent="#FF4655" TrackColor="#1E232E" ThumbColor="#F6F7FA" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="{:.2f}x" Font="SemiBold" TextColor="#E6E9EF" />
                </Grid>
            </VStack>
            <VStack Padding="14, 11" Spacing="8" Bg="#151820" BorderColor="#242936" BorderThickness="1" Radius="2">
                <Label Text="PRIVACY &amp; TELEMETRY" Font="Bold" FontSize="11.5" TextColor="#8E97A8" />
                <Box Height="1" Bg="#232834" />
                <Grid Columns="152, *" Gap="9" AutoFlow="true">
                    <Label Text="Perf Overlay" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="FpsToggle" Checked="true" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="FPS &amp; Frame Time Graph" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                    <Label Text="Streamer Mode" Font="SemiBold" FontSize="13.5" TextColor="#E4E8F0" VAlign="Center" />
                    <ToggleSwitch Name="StreamerToggle" Checked="false" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#F6F7FA" TrackRadius="2" ShowStateText="true" Label="Mask Lobby Callsigns" Font="SemiBold" TextColor="#C7CFDC" FontSize="13" />
                </Grid>
            </VStack>
        </VStack>

        <!-- Bottom Sharp Segmented Quality Preset Bar + Reset Action -->
        <HStack Padding="12, 8" Spacing="6" Bg="#13161D" BorderColor="#242936" BorderThickness="1" Radius="2">
            <Label Text="QUALITY" Font="Bold" FontSize="11" TextColor="#7A8394" VAlign="Center" Margin="2, 0, 6, 0" />
            <Button Name="PresetLow"   Text="LOW"    Font="SemiBold" Height="28" Bg="#1A1E26" HoverBg="#252B36" PressBg="#14171E" BorderColor="#2A303D" BorderThickness="1" Radius="2" FontSize="12" TextColor="#98A2B3" />
            <Button Name="PresetMed"   Text="MEDIUM" Font="SemiBold" Height="28" Bg="#1A1E26" HoverBg="#252B36" PressBg="#14171E" BorderColor="#2A303D" BorderThickness="1" Radius="2" FontSize="12" TextColor="#98A2B3" />
            <Button Name="PresetHigh"  Text="HIGH"   Font="SemiBold" Height="28" Bg="#1A1E26" HoverBg="#252B36" PressBg="#14171E" BorderColor="#2A303D" BorderThickness="1" Radius="2" FontSize="12" TextColor="#98A2B3" />
            <Button Name="PresetUltra" Text="ULTRA"  Font="Bold"     Height="28" Bg="#F6F7FA" HoverBg="#FFFFFF" PressBg="#DCE0E8" BorderColor="#F6F7FA" BorderThickness="1" Radius="2" FontSize="12" TextColor="#0E1013" />
            <Spacer />
            <Button Name="ResetBtn" Text="RESET DEFAULTS" Font="Bold" Height="28" Bg="#181C24" HoverBg="#232936" PressBg="#12151C" BorderColor="#313847" HoverBorderColor="#596378" BorderThickness="1" Radius="2" FontSize="11.5" TextColor="#C6CEDB" />
        </HStack>
    </VStack>
</DockPanel>
)NUI",
            // 4: Blank Canvas
            R"NUI(<Canvas Name="BlankCanvas" Bg="#141821" />)NUI"
        };
    }

    UIStoryboard& UIEditorWorkspace::ActiveStoryboard()
    {
        if (m_ActiveStoryboardIdx > 0 && static_cast<size_t>(m_ActiveStoryboardIdx - 1) < m_ExtraStoryboards.size())
            return m_ExtraStoryboards[static_cast<size_t>(m_ActiveStoryboardIdx - 1)];
        return m_Storyboard;
    }

    UIEditorWorkspace::UIEditorWorkspace(UIContext* context, UIEditorOptions options)
        : m_Context(context)
        , m_Options(options)
    {
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        StyleClass = "Background";
        DrawBackground = true;
        Focusable = true;
        if (m_Options.EmbeddedMode)
        {
            m_ArtboardSize = { 1280.0f, 720.0f };
            m_StageZoom = 0.65f;
        }
        BuildChrome();

        // Hook declarative Trigger PlayStoryboard / StopStoryboard & InvokeCommand actions to this workspace
        WeakRef<UIEditorWorkspace> weakSelf(this);
        SetGlobalStoryboardActionHandler([weakSelf](std::string_view sbName, bool play)
        {
            Ref<UIEditorWorkspace> self = weakSelf.Lock();
            if (!self) return;
            UIStoryboard* target = nullptr;
            if (sbName.empty() || self->m_Storyboard.Name == sbName)
                target = &self->m_Storyboard;
            else
            {
                for (auto& sb : self->m_ExtraStoryboards)
                    if (sb.Name == sbName) { target = &sb; break; }
            }
            if (!target) return;
            if (play) { target->CurrentTime = 0.0f; target->Reversing = false; target->Play(); }
            else target->Stop();
        });
        SetGlobalCommandActionHandler([weakSelf](std::string_view cmdName, std::string_view param)
        {
            Ref<UIEditorWorkspace> self = weakSelf.Lock();
            if (!self) return;
            if (!self->m_DataContext.ExecuteCommand(cmdName, std::string(param)))
                self->ShowPreviewToast("Command '" + std::string(cmdName) + "'" + (param.empty() ? "" : (" (" + std::string(param) + ")")));
        });

        if (m_Options.LoadDefaultTemplate && !m_Options.EmbeddedMode)
        {
            LoadTemplate(0);
        }
        else
        {
            Ref<UIElement> blank = UIMarkup::LoadXmlString(
                R"(<Overlay Name="Root" Width="Fill" Height="Fill" HitTest="PassThrough"></Overlay>)");
            if (blank)
                AttachDocument(blank);
        }
    }

    void UIEditorWorkspace::OnUpdate(float dt)
    {
        UIElement::OnUpdate(dt);
        if (m_DocRoot)
        {
            auto applyAnim = [this](const std::string& targetName, UIAnimProp prop, float val)
            {
                if (UIElement* el = UIDataContext::FindByName(m_DocRoot.get(), targetName))
                    ApplyAnimValueToElement(*el, prop, val);
            };
            bool anyActivePlaying = false;
            if (m_Storyboard.Playing)
            {
                m_Storyboard.Update(dt, applyAnim);
                anyActivePlaying = true;
            }
            for (auto& sb : m_ExtraStoryboards)
            {
                if (sb.Playing)
                {
                    sb.Update(dt, applyAnim);
                    anyActivePlaying = true;
                }
            }
            if (anyActivePlaying)
                UpdateTimelineTimeLabel();

            const bool curPlaying = ActiveStoryboard().Playing;
            if (m_AnimPlayBtn && m_AnimPlayBtn->Active != curPlaying)
            {
                m_AnimPlayBtn->Icon = curPlaying ? EditorIcon::Pause : EditorIcon::Play;
                m_AnimPlayBtn->Active = curPlaying;
            }
        }

        // Smooth Ombras atmospheric background mood crossfade
        if (m_OmbrasMoodAnimating && m_DocRoot)
        {
            const float alpha = 1.0f - std::exp(-dt * 8.0f);
            auto lerpCol = [&](UIColor& cur, const UIColor& tgt) -> bool
            {
                cur += (tgt - cur) * alpha;
                const float d = std::abs(cur.r - tgt.r) + std::abs(cur.g - tgt.g) +
                                std::abs(cur.b - tgt.b) + std::abs(cur.a - tgt.a);
                if (d < 0.004f) { cur = tgt; return true; }
                return false;
            };
            const bool doneTop = lerpCol(m_OmbrasTintCurTop, m_OmbrasTintTargetTop);
            const bool doneBot = lerpCol(m_OmbrasTintCurBot, m_OmbrasTintTargetBot);
            const bool doneBg  = lerpCol(m_OmbrasBgTintCur,  m_OmbrasBgTintTarget);
            if (UIElement* tintBox = UIDataContext::FindByName(m_DocRoot.get(), "BackdropTint"))
            {
                tintBox->InlineStyle.FillColor = m_OmbrasTintCurTop;
                tintBox->InlineStyle.FillColorBottom = m_OmbrasTintCurBot;
                tintBox->InlineStyle.UseGradient = true;
            }
            if (auto* bgImg = dynamic_cast<UIImage*>(UIDataContext::FindByName(m_DocRoot.get(), "CathedralBackdrop")))
                bgImg->Tint = m_OmbrasBgTintCur;
            if (doneTop && doneBot && doneBg)
                m_OmbrasMoodAnimating = false;
        }

        // Smooth Hytale vitals bar animation (HP / Stamina / Mana)
        if (m_VitalsAnimating && m_DocRoot)
        {
            const float alpha = 1.0f - std::exp(-dt * 10.0f);
            auto stepVal = [&](float& cur, float tgt) -> bool
            {
                cur += (tgt - cur) * alpha;
                if (std::abs(cur - tgt) < 0.002f) { cur = tgt; return true; }
                return false;
            };
            const bool d1 = stepVal(m_HpCur, m_HpTarget);
            const bool d2 = stepVal(m_StamCur, m_StamTarget);
            const bool d3 = stepVal(m_ManaCur, m_ManaTarget);
            if (auto* hp = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(m_DocRoot.get(), "HpBar")))
            {
                hp->SetFraction(m_HpCur);
                hp->SetOverlayText(std::to_string(static_cast<int>(std::round(m_HpCur * 500.0f))) + " / 500");
            }
            if (auto* st = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(m_DocRoot.get(), "StaminaBar")))
            {
                st->SetFraction(m_StamCur);
                st->SetOverlayText(std::to_string(static_cast<int>(std::round(m_StamCur * 100.0f))) + " / 100");
            }
            if (auto* mn = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(m_DocRoot.get(), "ManaBar")))
                mn->SetFraction(m_ManaCur);
            if (d1 && d2 && d3)
                m_VitalsAnimating = false;
        }

        // Live Minecraft Launcher PLAY progress animation
        if (m_LaunchAnimActive && m_DocRoot)
        {
            m_LaunchProgress = std::min(1.0f, m_LaunchProgress + dt * 0.48f);
            if (auto* lp = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(m_DocRoot.get(), "LaunchProgress")))
            {
                lp->Visibility = UIVisibility::Visible;
                lp->SetFraction(m_LaunchProgress);
            }
            if (auto* btn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), "PlayBtn")))
            {
                const int pct = static_cast<int>(std::round(m_LaunchProgress * 100.0f));
                btn->SetText(m_LaunchProgress < 1.0f ? (std::to_string(pct) + "%") : "PLAY");
            }
            if (m_LaunchProgress >= 1.0f)
            {
                m_LaunchAnimActive = false;
                if (auto* lp = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(m_DocRoot.get(), "LaunchProgress")))
                    lp->Visibility = UIVisibility::Collapsed;
                ShowPreviewToast("Minecraft launched successfully!", { 0.0f, 0.72f, 0.38f, 1.0f });
            }
        }

        // Smooth Minecraft Launcher Hero Key Art crossfade + subtle settle zoom
        if (m_HeroFadeAnimating && m_DocRoot)
        {
            m_HeroFadeT = std::min(1.0f, m_HeroFadeT + dt * 2.2f);
            const float inv = 1.0f - m_HeroFadeT;
            const float ease = 1.0f - inv * inv * inv; // EaseOutCubic
            if (auto* hero = dynamic_cast<UIImage*>(UIDataContext::FindByName(m_DocRoot.get(), "HeroArt")))
            {
                hero->Opacity = ease;
                const float sc = 1.06f - 0.06f * ease;
                hero->RenderTransform.Scale = { sc, sc };
            }
            if (m_HeroFadeT >= 1.0f)
                m_HeroFadeAnimating = false;
        }

        // Update live active UI Scale readout in Fullscreen Preview bar
        if (m_FullscreenPreview && m_FullscreenScaleBox && m_FullscreenScaleBadge)
        {
            const float s = m_FullscreenScaleBox->GetActiveScale();
            char buf[24];
            std::snprintf(buf, sizeof(buf), "%.0f%%", static_cast<double>(s * 100.0f));
            if (m_FullscreenScaleBadge->Text != buf)
                m_FullscreenScaleBadge->Text = buf;
        }

        // Live preview toast countdown
        if (m_PreviewToastTimer > 0.0f)
        {
            m_PreviewToastTimer = std::max(0.0f, m_PreviewToastTimer - dt);
            if (m_PreviewToastBox)
            {
                m_PreviewToastBox->Opacity = m_PreviewToastTimer < 0.35f ? (m_PreviewToastTimer / 0.35f) : 1.0f;
                if (m_PreviewToastTimer <= 0.0f)
                    m_PreviewToastBox->Visible = false;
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
        if (m_DockSpace->IsPanelClosed(title))
            m_DockSpace->ReopenPanel(title); // (closed by its X: back where it was)
        if (!m_DockSpace->HasPanel(title))
        {
            if (title == "Add Element")     m_DockSpace->AddPanel(title, m_AddElementPanel, UIDockDropZone::OuterLeft, "", 0.22f);
            else if (title == "Navigator")  m_DockSpace->AddPanel(title, m_NavigatorPanel,  UIDockDropZone::Bottom, "Add Element", 0.48f);
            else if (title == "Animation")  m_DockSpace->AddPanel(title, m_TimelinePanel,   UIDockDropZone::Bottom, "Viewport", 0.28f);
            else if (title == "XML Code")   m_DockSpace->AddPanel(title, m_CodePanel,       UIDockDropZone::Center, "Viewport", 1.0f);
            else if (title == "Properties") m_DockSpace->AddPanel(title, m_PropertiesPanel, UIDockDropZone::OuterRight, "", 0.25f);
            else if (title == "Data")       m_DockSpace->AddPanel(title, m_DataPanel,       UIDockDropZone::Center, "Properties", 1.0f);
            else if (title == "Resources")  m_DockSpace->AddPanel(title, m_ResourcesPanel,  UIDockDropZone::Center, "Properties", 1.0f);
            else if (title == "Interactivity") m_DockSpace->AddPanel(title, m_InteractivityPanel, UIDockDropZone::Center, "Properties", 1.0f);
            else if (title == "Viewport")   m_DockSpace->AddPanel(title, m_ViewportPanel,   UIDockDropZone::Center, "XML Code", 1.0f);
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
        if (title == "Resources" && !m_ResourcesPopulated) RebuildResourcesPanel(false);
        SetStatus("Focused " + title + " panel.");
    }

    std::vector<std::string> UIEditorWorkspace::GetDockPanelTitles() const
    {
        return { "Viewport", "XML Code", "Animation", "Add Element", "Navigator", "Properties", "Interactivity", "Data", "Resources" };
    }

    void UIEditorWorkspace::DockDefaultPanels()
    {
        // Default Noesis Studio layout:
        // Left-Top: Add Element | Left-Bottom: Navigator
        // Center-Top: Viewport + XML Code | Center-Bottom: Animation Timeline
        // Right: Properties + Interactivity + Data + Resources
        const std::pair<const char*, Ref<UIElement>> contents[] = {
            { "Viewport", m_ViewportPanel }, { "XML Code", m_CodePanel }, { "Animation", m_TimelinePanel },
            { "Add Element", m_AddElementPanel }, { "Navigator", m_NavigatorPanel }, { "Properties", m_PropertiesPanel },
            { "Interactivity", m_InteractivityPanel }, { "Data", m_DataPanel }, { "Resources", m_ResourcesPanel } };
        for (const auto& [title, content] : contents)
            if (content && content->GetParent())
                content->GetParent()->RemoveChild(content); // (Reset: out of the old tab panels first)
        m_DockSpace->AddPanel("Viewport",      m_ViewportPanel,      UIDockDropZone::Center, "", 1.0f);
        m_DockSpace->AddPanel("XML Code",      m_CodePanel,          UIDockDropZone::Center, "Viewport", 1.0f);
        m_DockSpace->AddPanel("Animation",     m_TimelinePanel,      UIDockDropZone::Bottom, "Viewport", 0.24f);
        m_DockSpace->AddPanel("Add Element",   m_AddElementPanel,    UIDockDropZone::OuterLeft, "", 0.21f);
        m_DockSpace->AddPanel("Navigator",     m_NavigatorPanel,     UIDockDropZone::Bottom, "Add Element", 0.48f);
        m_DockSpace->AddPanel("Properties",    m_PropertiesPanel,    UIDockDropZone::OuterRight, "", 0.24f);
        m_DockSpace->AddPanel("Interactivity", m_InteractivityPanel, UIDockDropZone::Center, "Properties", 1.0f);
        m_DockSpace->AddPanel("Data",          m_DataPanel,          UIDockDropZone::Center, "Properties", 1.0f);
        m_DockSpace->AddPanel("Resources",     m_ResourcesPanel,     UIDockDropZone::Center, "Properties", 1.0f);

        if (auto vpNode = m_DockSpace->FindNodeByPanelTitle("Viewport"); vpNode && vpNode->TabPanel)
            vpNode->TabPanel->SetActiveTab(0);
        if (auto prNode = m_DockSpace->FindNodeByPanelTitle("Properties"); prNode && prNode->TabPanel)
            prNode->TabPanel->SetActiveTab(0);
    }

    void UIEditorWorkspace::ResetDockLayout()
    {
        if (!m_DockSpace)
            return;
        m_DockSpace->ClearPanels();
        DockDefaultPanels();
        m_DockSpace->MarkLayoutDirty();
    }

    void UIEditorWorkspace::BuildChrome()
    {
        m_RootDock = MakeUI<UIDockPanel>(true, 0.0f);
        m_RootDock->WidthMode = UISizeMode::Fill;
        m_RootDock->HeightMode = UISizeMode::Fill;
        auto& rootDock = m_RootDock;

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

        addRailBtn("RailAdd",           EditorIcon::Plus,          "Add Element Panel",             [this]() { FocusDockPanel("Add Element"); });
        addRailBtn("RailNavigator",     EditorIcon::Layers,        "Navigator Hierarchy",           [this]() { FocusDockPanel("Navigator"); });
        addRailBtn("RailAnimation",     EditorIcon::Animation,     "Animation Timeline",            [this]() { FocusDockPanel("Animation"); });
        addRailBtn("RailInteractivity", EditorIcon::Interactivity, "Interactivity (States & Triggers)", [this]() { FocusDockPanel("Interactivity"); });
        addRailBtn("RailData",          EditorIcon::Data,          "Design-Time Data Panel",        [this]() { FocusDockPanel("Data"); });
        addRailBtn("RailResources",     EditorIcon::Resources,     "Resources & Assets Browser",    [this]() { FocusDockPanel("Resources"); });
        addRailBtn("RailCode",          EditorIcon::Code,          "XML Code Panel",                [this]() { FocusDockPanel("XML Code"); });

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
        if (!m_Options.EmbeddedMode)
            m_ThemeBtn = addRailBtn("RailTheme", EditorIcon::Sun, "Toggle Dark / Light Theme", [this]() { SetLightTheme(!m_LightTheme); });

        rootDock->AddChild(m_ActivityRail);

        // =====================================================================
        // 2. Compact 28px Status Bar
        // =====================================================================
        auto statusBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        statusBar->Dock = UIDock::Bottom;
        statusBar->HeightMode = UISizeMode::Fixed;
        statusBar->FixedSize = { 0.0f, 28.0f };
        statusBar->StyleClass = "TopBar";
        statusBar->DrawBackground = true;
        statusBar->Padding = UIThickness::Symmetric(10.0f, 4.0f);

        m_BreadcrumbLabel = MakeUI<UILabel>("SettingsScreen", 15.5f);
        m_BreadcrumbLabel->VAlign = UIAlignment::Center;
        statusBar->AddChild(m_BreadcrumbLabel);
        statusBar->AddChild(MakeUI<UISpacer>(1.0f));

        m_StatusLabel = MakeUI<UILabel>("Click/Drag Add Element  |  Drag handles to resize  |  Drag tabs to dock/float", 15.5f);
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
        m_PropertiesPanel    = BuildPropertiesPanel();
        m_InteractivityPanel = BuildInteractivityPanel();
        m_DataPanel          = BuildDataPanel();
        m_ResourcesPanel     = BuildResourcesPanel();

        m_DockSpace = MakeUI<UIDockSpace>();
        m_DockSpace->SetContext(m_Context);
        m_DockSpace->WidthMode = UISizeMode::Fill;
        m_DockSpace->HeightMode = UISizeMode::Fill;

        // The tabs close (their X, a middle click, right-click > Hide Tab); the activity rail or the host's Window menu brings a
        // closed panel back where it was.
        m_DockSpace->SetTabsClosable(true);
        DockDefaultPanels();

        rootDock->AddChild(m_DockSpace);
        AddChild(rootDock);

        // =====================================================================
        // 4. Fullscreen Live Preview Overlay (F5 to toggle, Esc to exit)
        //    Slim 34px non-occluding top preview strip + 100% full-bleed stage below!
        // =====================================================================
        m_FullscreenOverlay = MakeUI<UIDockPanel>(true, 0.0f);
        m_FullscreenOverlay->Name = "FullscreenPreviewOverlay";
        m_FullscreenOverlay->WidthMode = UISizeMode::Fill;
        m_FullscreenOverlay->HeightMode = UISizeMode::Fill;
        m_FullscreenOverlay->DrawBackground = true;
        m_FullscreenOverlay->InlineStyle.FillColor = UIColor{ 0.05f, 0.06f, 0.08f, 1.0f };
        m_FullscreenOverlay->Visible = false;

        auto fsBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        fsBar->Name = "FullscreenHudBar";
        fsBar->Dock = UIDock::Top;
        fsBar->HeightMode = UISizeMode::Fixed;
        fsBar->FixedSize = { 0.0f, 34.0f };
        fsBar->Padding = UIThickness::Symmetric(12.0f, 4.0f);
        fsBar->DrawBackground = true;
        fsBar->InlineStyle.FillColor = UIColor{ 0.055f, 0.063f, 0.080f, 1.0f };
        fsBar->InlineStyle.BorderColor = UIColor{ 0.145f, 0.165f, 0.212f, 1.0f };
        fsBar->InlineStyle.BorderThickness = 1.0f;

        auto liveDot = MakeUI<UIElement>();
        liveDot->WidthMode = UISizeMode::Fixed;
        liveDot->HeightMode = UISizeMode::Fixed;
        liveDot->FixedSize = { 7.0f, 7.0f };
        liveDot->VAlign = UIAlignment::Center;
        liveDot->DrawBackground = true;
        liveDot->InlineStyle.FillColor = UIColor{ 0.133f, 0.773f, 0.369f, 1.0f };
        liveDot->InlineStyle.CornerRadius = UICornerRadius::All(3.5f);
        fsBar->AddChild(liveDot);

        auto liveLbl = MakeUI<UILabel>("LIVE PREVIEW", 13.5f);
        liveLbl->FontName = "Bold";
        liveLbl->VAlign = UIAlignment::Center;
        liveLbl->InlineStyle.TextColor = UIColor{ 0.86f, 0.89f, 0.94f, 1.0f };
        fsBar->AddChild(liveLbl);

        if (!m_Options.EmbeddedMode)
        {
            m_FullscreenTemplateDrop = MakeUI<UIDropdown>(m_Context,
                std::vector<std::string>{ "Hytale HUD", "Minecraft Launcher", "Ombras Select", "AAA Settings", "Blank Canvas" }, 0,
                [this](int idx)
                {
                    LoadTemplate(idx);
                    if (m_FullscreenPreview)
                        ReplayIntroAnimation();
                });
            m_FullscreenTemplateDrop->WidthMode = UISizeMode::Fixed;
            m_FullscreenTemplateDrop->FixedSize = { 160.0f, 24.0f };
            m_FullscreenTemplateDrop->VAlign = UIAlignment::Center;
            fsBar->AddChild(m_FullscreenTemplateDrop);
        }

        // Unified Game-Engine UI Scale Selector (Auto Reference Resolution OR Minecraft-style fixed percentage!)
        m_FullscreenScaleDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{
                "UI Scale: Auto",
                "UI Scale: 100%",
                "UI Scale: 125%",
                "UI Scale: 150%",
                "UI Scale: 175%",
                "UI Scale: 200%",
                "UI Scale: 250%"
            }, 0,
            [this](int idx)
            {
                static constexpr float kFixedScales[] = { 1.0f, 1.0f, 1.25f, 1.50f, 1.75f, 2.00f, 2.50f };
                if (idx == 0) SetPreviewScaleMode(true, 1.0f);
                else if (idx >= 1 && idx <= 6) SetPreviewScaleMode(false, kFixedScales[idx]);
            });
        m_FullscreenScaleDrop->Name = "FullscreenScaleDrop";
        m_FullscreenScaleDrop->WidthMode = UISizeMode::Fixed;
        m_FullscreenScaleDrop->FixedSize = { 134.0f, 24.0f };
        m_FullscreenScaleDrop->VAlign = UIAlignment::Center;
        fsBar->AddChild(m_FullscreenScaleDrop);

        m_FullscreenScaleBadge = MakeUI<UILabel>("150%", 13.5f);
        m_FullscreenScaleBadge->FontName = "Bold";
        m_FullscreenScaleBadge->VAlign = UIAlignment::Center;
        m_FullscreenScaleBadge->InlineStyle.TextColor = UIColor{ 0.45f, 0.78f, 1.0f, 1.0f };
        fsBar->AddChild(m_FullscreenScaleBadge);

        auto hintLbl = MakeUI<UILabel>("F11: OS Fullscreen  |  Esc: Exit", 13.5f);
        hintLbl->VAlign = UIAlignment::Center;
        hintLbl->Margin = { 6.0f, 0.0f, 0.0f, 0.0f };
        hintLbl->InlineStyle.TextColor = UIColor{ 0.50f, 0.55f, 0.63f, 1.0f };
        fsBar->AddChild(hintLbl);

        fsBar->AddChild(MakeUI<UISpacer>(1.0f));

        auto replayBtn = MakeUI<UIButton>("Replay Anim", [this]() { ReplayIntroAnimation(); });
        replayBtn->Name = "BtnFullscreenReplay";
        replayBtn->StyleClasses.push_back("compact");
        replayBtn->InlineStyle.FillColor = UIColor{ 0.115f, 0.135f, 0.180f, 1.0f };
        replayBtn->HoverFillColor = UIColor{ 0.175f, 0.205f, 0.270f, 1.0f };
        replayBtn->InlineStyle.BorderColor = UIColor{ 0.22f, 0.26f, 0.34f, 1.0f };
        replayBtn->InlineStyle.BorderThickness = 1.0f;
        replayBtn->InlineStyle.CornerRadius = UICornerRadius::All(2.0f);
        replayBtn->InlineStyle.TextColor = UIColor{ 0.92f, 0.94f, 0.97f, 1.0f };
        replayBtn->VAlign = UIAlignment::Center;
        fsBar->AddChild(replayBtn);

        auto exitBtn = MakeUI<UIButton>("Exit [Esc]", [this]() { SetFullscreenPreview(false); });
        exitBtn->Name = "BtnFullscreenExit";
        exitBtn->StyleClasses.push_back("compact");
        exitBtn->InlineStyle.FillColor = UIColor{ 0.94f, 0.26f, 0.33f, 1.0f };
        exitBtn->HoverFillColor = UIColor{ 1.0f, 0.35f, 0.41f, 1.0f };
        exitBtn->PressFillColor = UIColor{ 0.80f, 0.19f, 0.25f, 1.0f };
        exitBtn->InlineStyle.BorderThickness = 0.0f;
        exitBtn->InlineStyle.CornerRadius = UICornerRadius::All(2.0f);
        exitBtn->InlineStyle.TextColor = UIColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        exitBtn->VAlign = UIAlignment::Center;
        fsBar->AddChild(exitBtn);

        m_FullscreenOverlay->AddChild(fsBar);

        m_FullscreenScaleBox = MakeUI<UIScaleBox>(true, UIVec2{ 960.0f, 540.0f }, 1.0f);
        m_FullscreenScaleBox->Name = "FullscreenScaleBox";

        m_FullscreenHost = MakeUI<UIOverlayBox>();
        m_FullscreenHost->Name = "FullscreenDocHost";
        m_FullscreenHost->WidthMode = UISizeMode::Fill;
        m_FullscreenHost->HeightMode = UISizeMode::Fill;
        m_FullscreenScaleBox->AddChild(m_FullscreenHost);
        m_FullscreenOverlay->AddChild(m_FullscreenScaleBox);

        AddChild(m_FullscreenOverlay);

        // =====================================================================
        // 5. Sleek Live Action Toast Pill (visible in both Play & Fullscreen!)
        // =====================================================================
        auto toast = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        toast->Name = "PreviewToast";
        toast->HAlign = UIAlignment::End;
        toast->VAlign = UIAlignment::End;
        toast->Margin = { 0.0f, 0.0f, 18.0f, 36.0f };
        toast->Padding = UIThickness::Symmetric(12.0f, 8.0f);
        toast->DrawBackground = true;
        toast->HitTestMode = UIHitTestMode::None;
        toast->InlineStyle.FillColor = UIColor{ 0.08f, 0.095f, 0.125f, 0.94f };
        toast->InlineStyle.BorderColor = UIColor{ 0.24f, 0.28f, 0.36f, 0.95f };
        toast->InlineStyle.BorderThickness = 1.0f;
        toast->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
        toast->InlineStyle.ShadowColor = UIColor{ 0.0f, 0.0f, 0.0f, 0.55f };
        toast->InlineStyle.ShadowBlur = 14.0f;
        toast->InlineStyle.ShadowOffset = { 0.0f, 4.0f };
        toast->Visible = false;

        m_PreviewToastAccent = MakeUI<UIElement>();
        m_PreviewToastAccent->WidthMode = UISizeMode::Fixed;
        m_PreviewToastAccent->HeightMode = UISizeMode::Fixed;
        m_PreviewToastAccent->FixedSize = { 3.0f, 16.0f };
        m_PreviewToastAccent->VAlign = UIAlignment::Center;
        m_PreviewToastAccent->DrawBackground = true;
        m_PreviewToastAccent->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 1.0f };
        toast->AddChild(m_PreviewToastAccent);

        m_PreviewToastLabel = MakeUI<UILabel>("", 15.0f);
        m_PreviewToastLabel->FontName = "SemiBold";
        m_PreviewToastLabel->VAlign = UIAlignment::Center;
        m_PreviewToastLabel->InlineStyle.TextColor = UIColor{ 0.95f, 0.96f, 0.98f, 1.0f };
        toast->AddChild(m_PreviewToastLabel);

        m_PreviewToastBox = toast;
        AddChild(m_PreviewToastBox);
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

        if (!m_Options.EmbeddedMode)
        {
            m_TemplateDrop = MakeUI<UIDropdown>(m_Context,
                std::vector<std::string>{ "Hytale HUD", "Minecraft Launcher", "Ombras Select", "AAA Settings", "Blank Canvas" }, 0,
                [this](int idx) { LoadTemplate(idx); });
            m_TemplateDrop->WidthMode = UISizeMode::Fixed;
            m_TemplateDrop->FixedSize = { 160.0f, 26.0f };
            m_TemplateDrop->VAlign = UIAlignment::Center;
            bar->AddChild(m_TemplateDrop);
        }

        auto addFlatBtn = [&](const char* name, EditorIcon ic, const char* tip, std::function<void()> fn) -> Ref<StudioIconButton>
        {
            auto b = MakeUI<StudioIconButton>(ic, tip, std::move(fn), false, 28.0f);
            b->Name = name;
            b->VAlign = UIAlignment::Center;
            bar->AddChild(b);
            return b;
        };
        m_UndoBtn = addFlatBtn("BtnUndo", EditorIcon::Undo, "Undo (nothing to undo)", [this]() { Undo(); });
        m_RedoBtn = addFlatBtn("BtnRedo", EditorIcon::Redo, "Redo (nothing to redo)", [this]() { Redo(); });
        addFlatBtn("BtnDuplicate", EditorIcon::Duplicate, "Duplicate (Ctrl+D)", [this]() { DuplicateSelected(); });
        addFlatBtn("BtnDelete",    EditorIcon::Trash,     "Delete (Del)",       [this]() { DeleteSelected(); });
        UpdateHistoryButtons();

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        m_PlayBtn = MakeUI<UIButton>("Start", [this]()
        {
            SetViewMode(m_ViewMode == EditorViewMode::Play ? EditorViewMode::Design : EditorViewMode::Play);
        });
        m_PlayBtn->Name = "BtnPlayMode";
        m_PlayBtn->StyleClasses.push_back("compact");
        m_PlayBtn->HeightMode = UISizeMode::Fixed;
        m_PlayBtn->FixedSize = { 0.0f, 26.0f };
        m_PlayBtn->MinSize = { 54.0f, 26.0f };
        m_PlayBtn->Tooltip = "Play / Stop interactive preview in viewport";
        m_PlayBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_PlayBtn);

        m_FullscreenBtn = MakeUI<UIButton>("Fullscreen", [this]()
        {
            SetFullscreenPreview(!m_FullscreenPreview);
        });
        m_FullscreenBtn->Name = "BtnFullscreen";
        m_FullscreenBtn->StyleClasses.push_back("compact");
        m_FullscreenBtn->HeightMode = UISizeMode::Fixed;
        m_FullscreenBtn->FixedSize = { 0.0f, 26.0f };
        m_FullscreenBtn->MinSize = { 82.0f, 26.0f };
        m_FullscreenBtn->Tooltip = "Fullscreen Live Preview (F5 to toggle, Esc to exit)";
        m_FullscreenBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_FullscreenBtn);

        addFlatBtn("BtnReplayAnim", EditorIcon::SkipStart, "Replay Intro Animation", [this]() { ReplayIntroAnimation(); });

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        auto artDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "748 x 492", "960 x 540", "1280 x 720", "1920 x 1080", "Phone 390", "Fill Stage" },
            m_Options.EmbeddedMode ? 2 : 0,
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
        artDrop->FixedSize = { 116.0f, 26.0f };
        artDrop->VAlign = UIAlignment::Center;
        bar->AddChild(artDrop);

        addFlatBtn("BtnZoomOut", EditorIcon::ZoomOut, "Zoom Out", [this]()
        {
            m_StageZoom = std::clamp(m_StageZoom * 0.9f, 0.25f, 3.0f);
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get())) ov->ApplyStageTransform();
            UpdateZoomLabel();
        });
        m_ZoomLabel = MakeUI<UILabel>("100%", 15.5f);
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
        if (!m_Options.EmbeddedMode)
        {
            m_PathInput = MakeUI<UITextInput>(m_CurrentPath.string(), "screen.nui");
            m_PathInput->WidthMode = UISizeMode::Fixed;
            m_PathInput->FixedSize = { 180.0f, 26.0f };
            m_PathInput->VAlign = UIAlignment::Center;
            hdr->AddChild(m_PathInput);

            auto loadBtn = MakeUI<UIButton>("Load", [this]() { LoadDocument(m_PathInput->Text); });
            loadBtn->StyleClasses.push_back("compact");
            loadBtn->VAlign = UIAlignment::Center;
            hdr->AddChild(loadBtn);
        }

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
            // Responsive 2-4 column borderless icon grid (2-3 cols in narrow engine docks, 4 cols in wide studio)
            auto grid = MakeUI<UIGridBox>(4, 4.0f, 4.0f);
            grid->MinColumnWidth = 40.0f;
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
            { EditorIcon::Fullscreen,    "ScaleBox",   "ScaleBox" },
            { EditorIcon::LayoutScroll,  "ScrollView", "Scroll" },
            { EditorIcon::LayoutVStack,  "ItemsRepeater", "Repeater" },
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
            { EditorIcon::Animation,      "Lottie",       "Lottie" },
            { EditorIcon::Video,          "Video",        "Video" },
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
        m_TreeView->RowHeight = 31.0f;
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

    void UIEditorWorkspace::RefreshStoryboardSelector()
    {
        if (auto* tc = dynamic_cast<TimelineCanvasWidget*>(m_TimelineCanvas.get()))
        {
            tc->Storyboard = &ActiveStoryboard();
            tc->SelectedTrack = -1;
            tc->SelectedKey = -1;
        }
        if (m_StoryboardDrop)
        {
            std::vector<std::string> names;
            names.push_back(m_Storyboard.Name.empty() ? "Main" : m_Storyboard.Name);
            for (const auto& sb : m_ExtraStoryboards)
                names.push_back(sb.Name.empty() ? "Storyboard" : sb.Name);
            m_ActiveStoryboardIdx = std::clamp(m_ActiveStoryboardIdx, 0, static_cast<int>(names.size()) - 1);
            m_StoryboardDrop->SetItems(names);
            m_StoryboardDrop->SetSelectedIndex(m_ActiveStoryboardIdx, false);
        }
        if (m_AnimLoopBtn) m_AnimLoopBtn->Active = ActiveStoryboard().Loop;
        if (m_AnimDurDrag) m_AnimDurDrag->Value = ActiveStoryboard().Duration;
        if (m_AnimAutoRevBtn)
        {
            const bool ar = ActiveStoryboard().AutoReverse;
            m_AnimAutoRevBtn->InlineStyle.FillColor = ar ? UIColor{ 0.216f, 0.580f, 1.0f, 0.24f } : UIColor{ 0.078f, 0.078f, 0.086f, 1.0f };
            m_AnimAutoRevBtn->InlineStyle.BorderColor = ar ? UIColor{ 0.216f, 0.580f, 1.0f, 0.80f } : UIColor{ 0.220f, 0.220f, 0.239f, 1.0f };
        }
        UpdateTimelineTimeLabel();
    }

    Ref<UIElement> UIEditorWorkspace::BuildTimelinePanel()
    {
        auto root = MakeUI<UIDockPanel>(true, 0.0f);
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;

        // Transport bar (Noesis Studio 4.0 Multi-Storyboard Animation Timeline controls)
        auto bar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        bar->Dock = UIDock::Top;
        bar->HeightMode = UISizeMode::Fixed;
        bar->FixedSize = { 0.0f, 36.0f };
        bar->StyleClass = "TopBar";
        bar->DrawBackground = true;
        bar->Padding = UIThickness::Symmetric(8.0f, 4.0f);

        auto stylePillBtn = [](const Ref<UIButton>& b, bool accent = false)
        {
            b->StyleClasses.push_back("compact");
            b->HeightMode = UISizeMode::Fixed;
            b->FixedSize = { 0.0f, 26.0f };
            b->InlineStyle.BorderThickness = 1.0f;
            b->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            b->InlineStyle.FontSize = 14.0f;
            b->VAlign = UIAlignment::Center;
            if (accent)
            {
                b->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.18f };
                b->HoverFillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.34f };
                b->InlineStyle.BorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.72f };
                b->InlineStyle.TextToken = "$Text";
            }
            else
            {
                b->InlineStyle.FillToken = "$InputBg";
                b->InlineStyle.BorderToken = "$Border";
                b->InlineStyle.TextToken = "$TextMuted";
            }
        };

        // Multi-Storyboard selector + "+ New" button
        m_StoryboardDrop = MakeUI<UIDropdown>(m_Context, std::vector<std::string>{ "HUDIntro" }, 0, [this](int idx)
        {
            m_ActiveStoryboardIdx = idx;
            RefreshStoryboardSelector();
        });
        m_StoryboardDrop->WidthMode = UISizeMode::Fixed;
        m_StoryboardDrop->FixedSize = { 116.0f, 26.0f };
        m_StoryboardDrop->VAlign = UIAlignment::Center;
        m_StoryboardDrop->Tooltip = "Switch active Storyboard";
        bar->AddChild(m_StoryboardDrop);

        auto newSbBtn = MakeUI<UIButton>("+SB", [this]()
        {
            UIStoryboard sb;
            sb.Name = "Storyboard_" + std::to_string(m_ExtraStoryboards.size() + 2);
            sb.Duration = 1.5f;
            m_ExtraStoryboards.push_back(std::move(sb));
            m_ActiveStoryboardIdx = static_cast<int>(m_ExtraStoryboards.size());
            RefreshStoryboardSelector();
            SetStatus("Created storyboard '" + ActiveStoryboard().Name + "'");
        });
        newSbBtn->Tooltip = "Create new Storyboard";
        newSbBtn->MinSize = { 38.0f, 26.0f };
        stylePillBtn(newSbBtn, false);
        bar->AddChild(newSbBtn);

        auto skipBtn = MakeUI<StudioIconButton>(EditorIcon::SkipStart, "Jump to 0.00s", [this]()
        {
            ActiveStoryboard().CurrentTime = 0.0f;
            ActiveStoryboard().Reversing = false;
            EvaluateStoryboardAt(0.0f);
        }, false, 26.0f);
        skipBtn->VAlign = UIAlignment::Center;
        bar->AddChild(skipBtn);

        m_AnimPlayBtn = MakeUI<StudioIconButton>(EditorIcon::Play, "Play / Pause Animation", [this]()
        {
            UIStoryboard& sb = ActiveStoryboard();
            if (sb.Playing)
            {
                sb.Pause();
                m_AnimPlayBtn->Icon = EditorIcon::Play;
                m_AnimPlayBtn->Active = false;
            }
            else
            {
                if (sb.CurrentTime >= sb.Duration - 0.01f)
                {
                    sb.CurrentTime = 0.0f;
                    sb.Reversing = false;
                }
                sb.Play();
                m_AnimPlayBtn->Icon = EditorIcon::Pause;
                m_AnimPlayBtn->Active = true;
            }
        }, false, 26.0f);
        m_AnimPlayBtn->Name = "BtnAnimPlay";
        m_AnimPlayBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_AnimPlayBtn);

        auto stopBtn = MakeUI<StudioIconButton>(EditorIcon::Stop, "Stop & Reset", [this]()
        {
            ActiveStoryboard().Stop();
            if (m_AnimPlayBtn) { m_AnimPlayBtn->Icon = EditorIcon::Play; m_AnimPlayBtn->Active = false; }
            EvaluateStoryboardAt(0.0f);
        }, false, 26.0f);
        stopBtn->VAlign = UIAlignment::Center;
        bar->AddChild(stopBtn);

        m_AnimLoopBtn = MakeUI<StudioIconButton>(EditorIcon::Loop, "Toggle Loop", [this]()
        {
            UIStoryboard& sb = ActiveStoryboard();
            sb.Loop = !sb.Loop;
            m_AnimLoopBtn->Active = sb.Loop;
        }, m_Storyboard.Loop, 26.0f);
        m_AnimLoopBtn->VAlign = UIAlignment::Center;
        bar->AddChild(m_AnimLoopBtn);

        m_AnimAutoRevBtn = MakeUI<UIButton>("Rev", [this]()
        {
            UIStoryboard& sb = ActiveStoryboard();
            sb.AutoReverse = !sb.AutoReverse;
            RefreshStoryboardSelector();
            SetStatus(sb.AutoReverse ? "AutoReverse enabled." : "AutoReverse disabled.");
        });
        m_AnimAutoRevBtn->Tooltip = "Toggle AutoReverse (ping-pong playback)";
        m_AnimAutoRevBtn->MinSize = { 38.0f, 26.0f };
        stylePillBtn(m_AnimAutoRevBtn, false);
        bar->AddChild(m_AnimAutoRevBtn);

        m_AnimDurDrag = MakeUI<UIDragScalar>(1.4f, 0.05f, [this](float v)
        {
            ActiveStoryboard().Duration = std::clamp(v, 0.2f, 20.0f);
            UpdateTimelineTimeLabel();
        });
        m_AnimDurDrag->Min = 0.2f; m_AnimDurDrag->Max = 20.0f; m_AnimDurDrag->Format = "{:.1f}s";
        m_AnimDurDrag->WidthMode = UISizeMode::Fixed;
        m_AnimDurDrag->FixedSize = { 50.0f, 26.0f };
        m_AnimDurDrag->VAlign = UIAlignment::Center;
        m_AnimDurDrag->Tooltip = "Storyboard Duration (seconds)";
        bar->AddChild(m_AnimDurDrag);

        m_AnimTimeLabel = MakeUI<UILabel>("0.00 / 2.00s", 14.0f);
        m_AnimTimeLabel->VAlign = UIAlignment::Center;
        m_AnimTimeLabel->Margin = { 4.0f, 0.0f, 4.0f, 0.0f };
        bar->AddChild(m_AnimTimeLabel);

        bar->AddChild(MakeUI<UISpacer>(1.0f));

        auto propDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "Opacity", "TranslateX", "TranslateY", "ScaleX", "ScaleY", "Width", "Height", "Rotation" }, 0,
            [this](int idx) { m_SelectedAnimProp = static_cast<UIAnimProp>(idx); });
        propDrop->WidthMode = UISizeMode::Fixed;
        propDrop->FixedSize = { 104.0f, 26.0f };
        propDrop->VAlign = UIAlignment::Center;
        bar->AddChild(propDrop);

        static constexpr UIEasing kEaseChoices[] = {
            UIEasing::Linear, UIEasing::EaseOutQuad, UIEasing::EaseOutCubic,
            UIEasing::EaseOutExpo, UIEasing::EaseOutBack, UIEasing::EaseInOutBounce
        };
        auto easeDrop = MakeUI<UIDropdown>(m_Context,
            std::vector<std::string>{ "Linear", "OutQuad", "OutCubic", "OutExpo", "OutBack", "Bounce" }, 2,
            [this](int idx)
            {
                if (idx >= 0 && idx < static_cast<int>(std::size(kEaseChoices)))
                {
                    m_SelectedEasing = kEaseChoices[idx];
                    // Also update currently selected keyframe's easing if one is selected!
                    UIStoryboard& sb = ActiveStoryboard();
                    if (m_SelectedKfTrack >= 0 && m_SelectedKfTrack < static_cast<int>(sb.Tracks.size()))
                    {
                        auto& kfs = sb.Tracks[static_cast<size_t>(m_SelectedKfTrack)].Keyframes;
                        if (m_SelectedKfIndex >= 0 && m_SelectedKfIndex < static_cast<int>(kfs.size()))
                        {
                            kfs[static_cast<size_t>(m_SelectedKfIndex)].Easing = m_SelectedEasing;
                            EvaluateStoryboardAt(sb.CurrentTime);
                        }
                    }
                }
            });
        easeDrop->WidthMode = UISizeMode::Fixed;
        easeDrop->FixedSize = { 90.0f, 26.0f };
        easeDrop->VAlign = UIAlignment::Center;
        easeDrop->Tooltip = "Keyframe Easing curve";
        bar->AddChild(easeDrop);

        auto addKfBtn = MakeUI<UIButton>("+ Keyframe", [this]()
        {
            Ref<UIElement> sel = m_Selected.Lock();
            if (!sel) return;
            if (sel->Name.empty())
                sel->Name = std::string(UIRegistry::Get().GetTagName(*sel)) + "_" + std::to_string(sel->GetId() % 1000);
            UIStoryboard& sb = ActiveStoryboard();
            const float v = ReadAnimValueFromElement(*sel, m_SelectedAnimProp);
            sb.FindOrAddTrack(sel->Name, m_SelectedAnimProp).SetKeyframe(sb.CurrentTime, v, m_SelectedEasing);
            SetStatus("Keyframed " + sel->Name + "." + UIAnimPropName(m_SelectedAnimProp) + " (" + UIEasingName(m_SelectedEasing) + ") at " + FormatSec(sb.CurrentTime));
        });
        addKfBtn->Name = "BtnAddKeyframe";
        addKfBtn->MinSize = { 92.0f, 26.0f };
        stylePillBtn(addKfBtn, true);
        bar->AddChild(addKfBtn);

        auto delKfBtn = MakeUI<UIButton>("Del Key", [this]()
        {
            UIStoryboard& sb = ActiveStoryboard();
            if (m_SelectedKfTrack >= 0 && m_SelectedKfTrack < static_cast<int>(sb.Tracks.size()))
            {
                auto& kfs = sb.Tracks[static_cast<size_t>(m_SelectedKfTrack)].Keyframes;
                if (m_SelectedKfIndex >= 0 && m_SelectedKfIndex < static_cast<int>(kfs.size()))
                {
                    kfs.erase(kfs.begin() + m_SelectedKfIndex);
                    if (kfs.empty())
                        sb.Tracks.erase(sb.Tracks.begin() + m_SelectedKfTrack);
                    m_SelectedKfTrack = m_SelectedKfIndex = -1;
                    if (auto* tc = dynamic_cast<TimelineCanvasWidget*>(m_TimelineCanvas.get()))
                    {
                        tc->SelectedTrack = -1;
                        tc->SelectedKey = -1;
                    }
                    EvaluateStoryboardAt(sb.CurrentTime);
                    SetStatus("Deleted selected keyframe.");
                    return;
                }
            }
            SetStatus("Click a keyframe diamond first to delete it.");
        });
        delKfBtn->MinSize = { 62.0f, 26.0f };
        stylePillBtn(delKfBtn, false);
        bar->AddChild(delKfBtn);

        auto clearBtn = MakeUI<UIButton>("Clear", [this]()
        {
            ActiveStoryboard().Tracks.clear();
            m_SelectedKfTrack = m_SelectedKfIndex = -1;
            SetStatus("Cleared animation tracks.");
        });
        clearBtn->MinSize = { 52.0f, 26.0f };
        stylePillBtn(clearBtn, false);
        clearBtn->HoverFillColor = UIColor{ 0.835f, 0.310f, 0.333f, 0.22f };
        clearBtn->HoverBorderColor = UIColor{ 0.835f, 0.310f, 0.333f, 0.75f };
        bar->AddChild(clearBtn);

        root->AddChild(bar);

        m_TimelineCanvas = MakeUI<TimelineCanvasWidget>(&m_Storyboard,
            [this](float t) { EvaluateStoryboardAt(t); },
            [this](int tr, int kf)
            {
                m_SelectedKfTrack = tr;
                m_SelectedKfIndex = kf;
            });
        root->AddChild(m_TimelineCanvas);
        return root;
    }

    Ref<UIElement> UIEditorWorkspace::BuildInteractivityPanel()
    {
        auto scroll = MakeUI<UIScrollView>();
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        scroll->Padding = UIThickness::All(8.0f);
        m_InteractivityList = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        m_InteractivityList->WidthMode = UISizeMode::Fill;
        scroll->AddChild(m_InteractivityList);
        return scroll;
    }

    void UIEditorWorkspace::RebuildInteractivityPanel()
    {
        if (!m_InteractivityList) return;
        m_InteractivityList->ClearChildren();

        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel)
        {
            auto lbl = MakeUI<UILabel>("Select an element to edit Visual States & Triggers.", 14.5f);
            lbl->WordWrap = true;
            lbl->InlineStyle.TextToken = "$TextMuted";
            m_InteractivityList->AddChild(lbl);
            return;
        }

        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        WeakRef<UIElement> weakSel(sel);

        auto styleBtn = [](const Ref<UIButton>& b, bool accent = false)
        {
            b->StyleClasses.push_back("compact");
            b->HeightMode = UISizeMode::Fixed;
            b->FixedSize = { 0.0f, 26.0f };
            b->InlineStyle.BorderThickness = 1.0f;
            b->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            b->InlineStyle.FontSize = 14.0f;
            if (accent)
            {
                b->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.20f };
                b->HoverFillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.35f };
                b->InlineStyle.BorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.78f };
                b->InlineStyle.TextToken = "$Text";
            }
            else
            {
                b->InlineStyle.FillToken = "$InputBg";
                b->InlineStyle.BorderToken = "$Border";
                b->InlineStyle.TextToken = "$TextMuted";
            }
        };

        // --- 1. Visual State Groups (Noesis Studio States Panel!) ---
        auto vsSec = MakeUI<UICollapsingHeader>("Visual States", true);
        auto vsStack = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        vsStack->WidthMode = UISizeMode::Fill;

        auto vsTop = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        vsTop->WidthMode = UISizeMode::Fill;
        auto addCommonBtn = MakeUI<UIButton>("+ CommonStates", [this, weakSel]()
        {
            if (Ref<UIElement> t = weakSel.Lock())
            {
                PushUndoSnapshot();
                UIVisualStateGroup grp;
                grp.Name = "CommonStates";
                grp.ActiveState = "Normal";
                grp.States.push_back({ "Normal", { { "", "Opacity", "1" }, { "", "ScaleX", "1" }, { "", "ScaleY", "1" } }, "" });
                grp.States.push_back({ "MouseOver", { { "", "Opacity", "1" }, { "", "ScaleX", "1.04" }, { "", "ScaleY", "1.04" } }, "" });
                grp.States.push_back({ "Pressed", { { "", "Opacity", "0.85" }, { "", "ScaleX", "0.98" }, { "", "ScaleY", "0.98" } }, "" });
                grp.States.push_back({ "Selected", { { "", "Opacity", "1" } }, "" });
                t->Interactive = true;
                t->HitTestMode = UIHitTestMode::Self;
                t->VisualStateGroups.push_back(std::move(grp));
                RebuildInteractivityPanel();
                RefreshCodeView();
                SetStatus("Added CommonStates visual state group.");
            }
        });
        addCommonBtn->Name = "BtnAddCommonStates";
        addCommonBtn->WidthMode = UISizeMode::Fill;
        styleBtn(addCommonBtn, true);
        vsTop->AddChild(addCommonBtn);
        vsStack->AddChild(vsTop);

        if (sel->VisualStateGroups.empty())
        {
            auto empty = MakeUI<UILabel>("No VisualStateGroups on this element yet.", 14.0f);
            empty->InlineStyle.TextToken = "$TextMuted";
            vsStack->AddChild(empty);
        }
        else
        {
            for (size_t gi = 0; gi < sel->VisualStateGroups.size(); ++gi)
            {
                const UIVisualStateGroup& grp = sel->VisualStateGroups[gi];
                auto card = MakeUI<UIStackBox>(UIOrientation::Vertical, 5.0f);
                card->WidthMode = UISizeMode::Fill;
                card->DrawBackground = true;
                card->InlineStyle.FillToken = "$Surface1";
                card->InlineStyle.BorderToken = "$Border";
                card->InlineStyle.BorderThickness = 1.0f;
                card->InlineStyle.CornerRadius = UICornerRadius::All(4.0f);
                card->Padding = UIThickness::All(7.0f);

                auto hdrRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
                hdrRow->WidthMode = UISizeMode::Fill;
                auto gLbl = MakeUI<UILabel>(grp.Name + "  (" + grp.ActiveState + ")", 14.5f);
                gLbl->FontName = "SemiBold";
                gLbl->VAlign = UIAlignment::Center;
                hdrRow->AddChild(gLbl);
                hdrRow->AddChild(MakeUI<UISpacer>(1.0f));
                auto delGrp = MakeUI<UIButton>("x", [this, weakSel, gi]()
                {
                    if (Ref<UIElement> t = weakSel.Lock(); t && gi < t->VisualStateGroups.size())
                    {
                        PushUndoSnapshot();
                        t->VisualStateGroups.erase(t->VisualStateGroups.begin() + static_cast<ptrdiff_t>(gi));
                        RebuildInteractivityPanel();
                        RefreshCodeView();
                    }
                });
                delGrp->WidthMode = UISizeMode::Fixed;
                delGrp->FixedSize = { 24.0f, 22.0f };
                styleBtn(delGrp, false);
                hdrRow->AddChild(delGrp);
                card->AddChild(hdrRow);

                // Clickable state preview switcher chips!
                auto chipGrid = MakeUI<UIGridBox>(2, 4.0f, 4.0f);
                chipGrid->MinColumnWidth = 76.0f;
                chipGrid->WidthMode = UISizeMode::Fill;
                for (const UIVisualState& st : grp.States)
                {
                    const bool active = (grp.ActiveState == st.Name);
                    auto chip = MakeUI<UIButton>(st.Name, [this, weakSel, gName = grp.Name, sName = st.Name]()
                    {
                        if (Ref<UIElement> t = weakSel.Lock())
                        {
                            GoToVisualState(*t, sName, gName);
                            RebuildInteractivityPanel();
                            RebuildInspector();
                            SetStatus("Activated VisualState '" + sName + "'");
                        }
                    });
                    chip->WidthMode = UISizeMode::Fill;
                    styleBtn(chip, active);
                    chipGrid->AddChild(chip);
                }
                card->AddChild(chipGrid);

                // Quick add setter to active state
                auto setRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
                setRow->WidthMode = UISizeMode::Fill;
                auto propIn = MakeUI<UITextInput>("", "Prop (Opacity)");
                propIn->WidthMode = UISizeMode::Fill;
                auto valIn = MakeUI<UITextInput>("", "Val");
                valIn->WidthMode = UISizeMode::Fill;
                auto addSetBtn = MakeUI<UIButton>("+Set", [this, weakSel, gi, propIn, valIn]()
                {
                    if (propIn->Text.empty()) return;
                    if (Ref<UIElement> t = weakSel.Lock(); t && gi < t->VisualStateGroups.size())
                    {
                        PushUndoSnapshot();
                        auto& g = t->VisualStateGroups[gi];
                        for (auto& st : g.States)
                        {
                            if (st.Name == g.ActiveState)
                            {
                                st.Setters.push_back({ "", propIn->Text, valIn->Text });
                                GoToVisualState(*t, g.ActiveState, g.Name);
                                break;
                            }
                        }
                        RebuildInteractivityPanel();
                        RefreshCodeView();
                    }
                });
                addSetBtn->FixedSize = { 44.0f, 26.0f };
                styleBtn(addSetBtn, false);
                setRow->AddChild(propIn); setRow->AddChild(valIn); setRow->AddChild(addSetBtn);
                card->AddChild(setRow);

                vsStack->AddChild(card);
            }
        }
        vsSec->AddContent(vsStack);
        m_InteractivityList->AddChild(vsSec);

        // --- 2. Triggers & Actions (Noesis Studio Interactivity Panel!) ---
        auto trSec = MakeUI<UICollapsingHeader>("Triggers & Actions", true);
        auto trStack = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        trStack->WidthMode = UISizeMode::Fill;

        // Add-Trigger builder row
        auto evDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Click", "MouseEnter", "MouseLeave", "Loaded", "DataEquals" }, 0);
        evDrop->WidthMode = UISizeMode::Fill;
        auto actDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "GoToState", "PlayStoryboard", "SetProperty", "InvokeCommand" }, 0);
        actDrop->WidthMode = UISizeMode::Fill;
        auto tgtIn = MakeUI<UITextInput>("", "Target (blank=self / Storyboard)");
        tgtIn->WidthMode = UISizeMode::Fill;
        auto argIn = MakeUI<UITextInput>("", "State / Property");
        argIn->WidthMode = UISizeMode::Fill;
        auto valArgIn = MakeUI<UITextInput>("", "Value (for SetProperty)");
        valArgIn->WidthMode = UISizeMode::Fill;

        auto addTrBtn = MakeUI<UIButton>("+ Add Trigger", [this, weakSel, evDrop, actDrop, tgtIn, argIn, valArgIn]()
        {
            if (Ref<UIElement> t = weakSel.Lock())
            {
                PushUndoSnapshot();
                static constexpr UITriggerEvent kEvs[] = { UITriggerEvent::Click, UITriggerEvent::MouseEnter, UITriggerEvent::MouseLeave, UITriggerEvent::Loaded, UITriggerEvent::DataEquals };
                static constexpr UIActionKind kActs[] = { UIActionKind::GoToState, UIActionKind::PlayStoryboard, UIActionKind::SetProperty, UIActionKind::InvokeCommand };
                UITrigger tr;
                tr.Event = kEvs[std::clamp(evDrop->GetSelectedIndex(), 0, 4)];
                UITriggerAction act;
                act.Kind = kActs[std::clamp(actDrop->GetSelectedIndex(), 0, 3)];
                act.TargetName = tgtIn->Text;
                act.Property = argIn->Text.empty() ? (act.Kind == UIActionKind::GoToState ? "MouseOver" : "Opacity") : argIn->Text;
                act.Value = valArgIn->Text;
                tr.Actions.push_back(std::move(act));
                t->Interactive = true;
                t->HitTestMode = UIHitTestMode::Self;
                t->Triggers.push_back(std::move(tr));
                RebuildInteractivityPanel();
                RefreshCodeView();
                SetStatus("Added Trigger to " + (t->Name.empty() ? "element" : t->Name));
            }
        });
        addTrBtn->Name = "BtnAddTrigger";
        addTrBtn->WidthMode = UISizeMode::Fill;
        styleBtn(addTrBtn, true);

        trStack->AddChild(evDrop);
        trStack->AddChild(actDrop);
        trStack->AddChild(tgtIn);
        trStack->AddChild(argIn);
        trStack->AddChild(valArgIn);
        trStack->AddChild(addTrBtn);

        for (size_t ti = 0; ti < sel->Triggers.size(); ++ti)
        {
            const UITrigger& tr = sel->Triggers[ti];
            auto card = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
            card->WidthMode = UISizeMode::Fill;
            card->DrawBackground = true;
            card->InlineStyle.FillToken = "$Surface1";
            card->InlineStyle.BorderToken = "$Border";
            card->InlineStyle.BorderThickness = 1.0f;
            card->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            card->Padding = UIThickness::Symmetric(8.0f, 5.0f);

            std::string desc = std::string(TriggerEventName(tr.Event));
            if (!tr.Actions.empty())
                desc += std::string(" -> ") + ActionKindName(tr.Actions[0].Kind) + "(" + tr.Actions[0].Property + ")";
            auto lbl = MakeUI<UILabel>(desc, 14.0f);
            lbl->VAlign = UIAlignment::Center;
            card->AddChild(lbl);
            card->AddChild(MakeUI<UISpacer>(1.0f));
            auto delBtn = MakeUI<UIButton>("x", [this, weakSel, ti]()
            {
                if (Ref<UIElement> t = weakSel.Lock(); t && ti < t->Triggers.size())
                {
                    PushUndoSnapshot();
                    t->Triggers.erase(t->Triggers.begin() + static_cast<ptrdiff_t>(ti));
                    RebuildInteractivityPanel();
                    RefreshCodeView();
                }
            });
            delBtn->WidthMode = UISizeMode::Fixed;
            delBtn->FixedSize = { 24.0f, 22.0f };
            styleBtn(delBtn, false);
            card->AddChild(delBtn);
            trStack->AddChild(card);
        }

        trSec->AddContent(trStack);
        m_InteractivityList->AddChild(trSec);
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
        auto scroll = MakeUI<UIScrollView>();
        scroll->WidthMode = UISizeMode::Fill;
        scroll->HeightMode = UISizeMode::Fill;
        scroll->Padding = UIThickness::All(8.0f);

        auto root = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        root->WidthMode = UISizeMode::Fill;

        // 1. Design-Time Data Sets (Noesis-style live state switcher + JSON/YAML exchange)
        auto presetSec = MakeUI<UICollapsingHeader>("Design-Time Data Sets", true);
        auto presetStack = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        presetStack->WidthMode = UISizeMode::Fill;

        m_DataSetBtns.clear();
        auto dsRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        dsRow->WidthMode = UISizeMode::Fill;
        auto addDsBtn = [&](const char* lbl, int idx)
        {
            auto b = MakeUI<UIButton>(lbl, [this, idx]() { ApplyDataSet(idx); });
            b->StyleClasses.push_back("compact");
            b->WidthMode = UISizeMode::Fill;
            b->HeightMode = UISizeMode::Fixed;
            b->FixedSize = { 0.0f, 28.0f };
            b->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            b->InlineStyle.FontSize = 14.5f;
            dsRow->AddChild(b);
            m_DataSetBtns.push_back(b);
        };
        addDsBtn("Default",  0);
        addDsBtn("Combat",   1);
        addDsBtn("Critical", 2);
        presetStack->AddChild(dsRow);

        // Engine data exchange: <screen>.data.json next to the .nui (JSON or YAML; arrays feed <ItemsRepeater>).
        auto ioRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        ioRow->WidthMode = UISizeMode::Fill;
        auto styleSubtleBtn = [](const Ref<UIButton>& b)
        {
            b->StyleClasses.push_back("compact");
            b->WidthMode = UISizeMode::Fill;
            b->HeightMode = UISizeMode::Fixed;
            b->FixedSize = { 0.0f, 26.0f };
            b->InlineStyle.FillToken = "$InputBg";
            b->InlineStyle.BorderToken = "$Border";
            b->InlineStyle.BorderThickness = 1.0f;
            b->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            b->InlineStyle.FontSize = 14.5f;
            b->InlineStyle.TextToken = "$TextMuted";
        };
        auto importBtn = MakeUI<UIButton>("Import JSON", [this]()
        {
            const auto p = UIDocument::DataPath(m_CurrentPath);
            std::string err;
            if (m_DataContext.LoadFromFile(p, &err))
            {
                ApplyDataContext();
                RebuildDataPanel();
                SetStatus("Imported data from '" + p.string() + "'");
            }
            else
                SetStatus("Import failed: " + err);
        });
        importBtn->Tooltip = "Load <screen>.data.json / .yaml into ViewModel";
        styleSubtleBtn(importBtn);

        auto exportBtn = MakeUI<UIButton>("Export JSON", [this]()
        {
            const auto p = UIDocument::DataPath(m_CurrentPath);
            SetStatus(m_DataContext.SaveToFile(p) ? "Exported data to '" + p.string() + "'" : "Export failed: '" + p.string() + "'");
        });
        exportBtn->Tooltip = "Save ViewModel snapshot to <screen>.data.json";
        styleSubtleBtn(exportBtn);

        ioRow->AddChild(importBtn);
        ioRow->AddChild(exportBtn);
        presetStack->AddChild(ioRow);
        presetSec->AddContent(presetStack);
        root->AddChild(presetSec);

        // 2. ViewModel Properties ({Binding Key})
        auto propsSec = MakeUI<UICollapsingHeader>("Properties ({Binding})", true);
        auto propsStack = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        propsStack->WidthMode = UISizeMode::Fill;

        auto addRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        addRow->WidthMode = UISizeMode::Fill;
        auto keyIn = MakeUI<UITextInput>("", "Key (e.g. Score)");
        keyIn->WidthMode = UISizeMode::Fill;
        auto valIn = MakeUI<UITextInput>("", "Value");
        valIn->WidthMode = UISizeMode::Fill;
        auto addBtn = MakeUI<UIButton>("+ Add", [this, keyIn, valIn]()
        {
            if (keyIn->Text.empty()) return;
            m_DataContext.Set(keyIn->Text, valIn->Text);
            keyIn->Text.clear();
            valIn->Text.clear();
            ApplyDataContext();
            RebuildDataPanel();
        });
        addBtn->StyleClasses.push_back("compact");
        addBtn->HeightMode = UISizeMode::Fixed;
        addBtn->FixedSize = { 60.0f, 28.0f };
        addBtn->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.18f };
        addBtn->HoverFillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.34f };
        addBtn->InlineStyle.BorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.72f };
        addBtn->InlineStyle.BorderThickness = 1.0f;
        addBtn->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
        addBtn->InlineStyle.FontSize = 14.5f;
        addBtn->InlineStyle.TextToken = "$Text";
        addRow->AddChild(keyIn);
        addRow->AddChild(valIn);
        addRow->AddChild(addBtn);
        propsStack->AddChild(addRow);

        m_DataList = MakeUI<UIStackBox>(UIOrientation::Vertical, 5.0f);
        m_DataList->WidthMode = UISizeMode::Fill;
        propsStack->AddChild(m_DataList);
        propsSec->AddContent(propsStack);
        root->AddChild(propsSec);

        // 3. Collections (ItemsRepeater sources)
        auto colSec = MakeUI<UICollapsingHeader>("Collections (ItemsSource)", true);
        m_DataCollectionsList = MakeUI<UIStackBox>(UIOrientation::Vertical, 5.0f);
        m_DataCollectionsList->WidthMode = UISizeMode::Fill;
        colSec->AddContent(m_DataCollectionsList);
        root->AddChild(colSec);

        scroll->AddChild(root);
        RebuildDataPanel();
        return scroll;
    }

    Ref<UIElement> UIEditorWorkspace::BuildResourcesPanel()
    {
        class LazyResourcesScrollView final : public UIScrollView
        {
        public:
            std::function<void()> OnFirstShow;
            bool Populated = false;

        protected:
            UIVec2 ComputeDesiredSize() override
            {
                if (!Populated)
                {
                    Populated = true;
                    if (OnFirstShow)
                        OnFirstShow();
                }
                return UIScrollView::ComputeDesiredSize();
            }
        };

        auto root = CreateRef<LazyResourcesScrollView>();
        root->WidthMode = UISizeMode::Fill;
        root->HeightMode = UISizeMode::Fill;
        root->Padding = UIThickness::All(8.0f);
        root->OnFirstShow = [this]()
        {
            if (!m_ResourcesPopulated)
                RebuildResourcesPanel(false);
        };

        auto stack = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        stack->WidthMode = UISizeMode::Fill;

        // 1. Font Assets browser (live typography specimen cards rendered in each actual font!)
        auto fontSec = MakeUI<UICollapsingHeader>("Font Assets", true);
        m_FontAssetsList = MakeUI<UIStackBox>(UIOrientation::Vertical, 5.0f);
        m_FontAssetsList->WidthMode = UISizeMode::Fill;
        fontSec->AddContent(m_FontAssetsList);
        stack->AddChild(fontSec);

        // 2. Live Visual Image & SVG Assets Browser (scans project assets lazily on first open)
        auto imgSec = MakeUI<UICollapsingHeader>("Assets Browser (Images & SVG)", true);
        auto imgStack = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        imgStack->WidthMode = UISizeMode::Fill;
        auto refreshBtn = MakeUI<UIButton>("Refresh Project Images", [this]() { RebuildResourcesPanel(true); });
        refreshBtn->StyleClasses.push_back("compact");
        refreshBtn->WidthMode = UISizeMode::Fill;
        refreshBtn->HeightMode = UISizeMode::Fixed;
        refreshBtn->FixedSize = { 0.0f, 24.0f };
        imgStack->AddChild(refreshBtn);
        m_ImageAssetsGrid = MakeUI<UIGridBox>(2, 6.0f, 6.0f);
        m_ImageAssetsGrid->MinColumnWidth = 96.0f;
        m_ImageAssetsGrid->WidthMode = UISizeMode::Fill;
        imgStack->AddChild(m_ImageAssetsGrid);
        imgSec->AddContent(imgStack);
        stack->AddChild(imgSec);

        // 2b. Brush & Style Presets (1-click apply to selected element!)
        auto presetSec = MakeUI<UICollapsingHeader>("Brush & Style Presets", true);
        m_PresetsList = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
        m_PresetsList->WidthMode = UISizeMode::Fill;
        presetSec->AddContent(m_PresetsList);
        stack->AddChild(presetSec);

        // 3. Color Resources ($Tokens)
        auto tokSec = MakeUI<UICollapsingHeader>("Color Resources ($Tokens)", true);
        m_ThemeList = MakeUI<UIStackBox>(UIOrientation::Vertical, 5.0f);
        m_ThemeList->WidthMode = UISizeMode::Fill;
        tokSec->AddContent(m_ThemeList);
        stack->AddChild(tokSec);

        // 4. Live Stylesheet (.nstyle CSS)
        auto cssSec = MakeUI<UICollapsingHeader>("Stylesheet (.nstyle CSS)", false);
        auto cssStack = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        cssStack->WidthMode = UISizeMode::Fill;
        m_CssEditor = MakeUI<UITextArea>(m_CustomCss, ".my-class {\n  background: #2B2B2E;\n}");
        m_CssEditor->WidthMode = UISizeMode::Fill;
        m_CssEditor->HeightMode = UISizeMode::Fixed;
        m_CssEditor->FixedSize = { 0.0f, 150.0f };
        cssStack->AddChild(m_CssEditor);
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
        applyCss->StyleClasses.push_back("compact");
        applyCss->WidthMode = UISizeMode::Fill;
        applyCss->HeightMode = UISizeMode::Fixed;
        applyCss->FixedSize = { 0.0f, 28.0f };
        applyCss->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.18f };
        applyCss->HoverFillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.34f };
        applyCss->InlineStyle.BorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.72f };
        applyCss->InlineStyle.BorderThickness = 1.0f;
        applyCss->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
        applyCss->InlineStyle.FontSize = 15.0f;
        applyCss->InlineStyle.TextToken = "$Text";
        cssStack->AddChild(applyCss);
        cssSec->AddContent(cssStack);
        stack->AddChild(cssSec);

        root->AddChild(stack);
        return root;
    }

    void UIEditorWorkspace::ApplyDataContext()
    {
        if (!m_DocRoot)
            return;
        // Design-time: any Command="X" the host has not bound shows what it would send (Play mode / Fullscreen preview).
        std::function<void(UIElement*)> collect = [&](UIElement* n)
        {
            if (!n) return;
            if (!n->Command.empty() && !m_DataContext.HasCommand(n->Command))
            {
                const std::string name = n->Command;
                m_DataContext.BindCommand(name, [this, name](const std::string& param)
                {
                    ShowPreviewToast("Command '" + name + "'" + (param.empty() ? std::string() : " (" + param + ")"));
                });
            }
            for (const auto& ch : n->GetChildren())
                collect(ch.get());
        };
        collect(m_DocRoot.get());
        m_DataContext.ApplyToTree(m_DocRoot.get());
    }

    void UIEditorWorkspace::EvaluateStoryboardAt(float timeSeconds)
    {
        UIStoryboard& sb = ActiveStoryboard();
        sb.CurrentTime = std::clamp(timeSeconds, 0.0f, std::max(0.1f, sb.Duration));
        if (m_DocRoot)
        {
            sb.Evaluate(sb.CurrentTime, [this](const std::string& targetName, UIAnimProp prop, float val)
            {
                if (UIElement* el = UIDataContext::FindByName(m_DocRoot.get(), targetName))
                    ApplyAnimValueToElement(*el, prop, val);
            });
        }
        UpdateTimelineTimeLabel();
    }

    void UIEditorWorkspace::UpdateTimelineTimeLabel()
    {
        const UIStoryboard& sb = ActiveStoryboard();
        if (m_AnimTimeLabel)
            m_AnimTimeLabel->Text = FormatSec(sb.CurrentTime) + " / " + FormatSec(sb.Duration);
    }

    void UIEditorWorkspace::ApplyDataSet(int presetIndex)
    {
        m_ActiveDataSet = presetIndex;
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
        m_LaunchAnimActive = false;
        m_LaunchProgress = 0.0f;
        m_OmbrasMoodAnimating = false;
        m_VitalsAnimating = false;
        m_HeroFadeAnimating = false;
        m_HeroFadeT = 1.0f;
        m_ActiveMcBgCycle = 0;
        m_ActiveHotbarSlot = 0;
        m_ActiveOmbrasCard = 0;
        m_ActiveMcEdition = 1;
        m_ActiveMcSubTab = 0;
        m_ActiveMcVersion = 0;
        m_ActiveSettingsPage = 0;
        m_ActiveSettingsPreset = 3;

        m_Storyboard = UIStoryboard{};
        m_ExtraStoryboards.clear();
        m_ActiveStoryboardIdx = 0;
        m_Storyboard.Name = "HUDIntro";
        m_Storyboard.Duration = 1.4f;
        m_Storyboard.Loop = false;

        m_DataContext = UIDataContext{};
        if (templateIndex == 0)
        {
            // Hytale HUD declarative {Binding ...} data & intro animation
            m_DataContext.Set("ScreenTitle", "EMERALD GROVE  -  ZONE 1");
            m_DataContext.Set("Level", "LVL 24");
            m_DataContext.Set("ActiveItem", "Sunblade  (1 / 9)");
            m_DataContext.Set("Health", "0.86");
            m_DataContext.Set("HealthText", "430 / 500");
            m_DataContext.Set("Stamina", "0.78");
            m_DataContext.Set("StaminaText", "78 / 100");
            m_DataContext.Set("Mana", "0.66");
            m_HpCur = m_HpTarget = 0.86f;
            m_StamCur = m_StamTarget = 0.78f;
            m_ManaCur = m_ManaTarget = 0.66f;

            auto& t1 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::TranslateY);
            t1.SetKeyframe(0.0f, -24.0f);
            t1.SetKeyframe(0.55f, 0.0f, UIEasing::EaseOutBack);
            auto& t2 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::Opacity);
            t2.SetKeyframe(0.0f, 0.10f);
            t2.SetKeyframe(0.45f, 1.0f, UIEasing::EaseOutCubic);
            auto& t3 = m_Storyboard.FindOrAddTrack("QuestTracker", UIAnimProp::TranslateX);
            t3.SetKeyframe(0.0f, 34.0f);
            t3.SetKeyframe(0.65f, 0.0f, UIEasing::EaseOutCubic);
            auto& t4 = m_Storyboard.FindOrAddTrack("HotbarCluster", UIAnimProp::TranslateY);
            t4.SetKeyframe(0.0f, 36.0f);
            t4.SetKeyframe(0.75f, 0.0f, UIEasing::EaseOutBack);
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
            t1.SetKeyframe(0.0f, -28.0f);
            t1.SetKeyframe(0.60f, 0.0f, UIEasing::EaseOutBack);
            auto& t2 = m_Storyboard.FindOrAddTrack("TitleBanner", UIAnimProp::Opacity);
            t2.SetKeyframe(0.0f, 0.0f);
            t2.SetKeyframe(0.45f, 1.0f, UIEasing::EaseOutCubic);
            auto& t3 = m_Storyboard.FindOrAddTrack("PlayBtnFrame", UIAnimProp::TranslateY);
            t3.SetKeyframe(0.0f, 26.0f);
            t3.SetKeyframe(0.72f, 0.0f, UIEasing::EaseOutBack);
            m_Storyboard.CurrentTime = 1.0f;
        }
        else if (templateIndex == 2)
        {
            // Ombras Character Select (Noesis showcase staggered reveal!)
            m_Storyboard.Name = "OmbrasReveal";
            m_DataContext.Set("ScreenTitle", "OMBRAS");
            m_DataContext.Set("Username", "valeria_07");
            m_DataContext.Set("SelectedClass", "DESPAIR  -  ASHEN PALADIN");
            m_DataContext.Set("SelectedLore", "Oathbound guardian of the drowned cathedral  |  Click cards to switch");
            m_OmbrasTintCurTop = m_OmbrasTintTargetTop = { 0.035f, 0.059f, 0.090f, 0.28f };
            m_OmbrasTintCurBot = m_OmbrasTintTargetBot = { 0.027f, 0.043f, 0.063f, 0.66f };
            m_OmbrasBgTintCur  = m_OmbrasBgTintTarget  = { 1.0f, 1.0f, 1.0f, 1.0f };

            auto& th = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::Opacity);
            th.SetKeyframe(0.0f, 0.0f);
            th.SetKeyframe(0.45f, 1.0f, UIEasing::EaseOutCubic);
            const char* cardNames[4] = { "Card1", "Card2", "Card3", "Card4" };
            for (int i = 0; i < 4; ++i)
            {
                const float startT = 0.06f * static_cast<float>(i);
                const float endT = 0.55f + 0.11f * static_cast<float>(i);
                auto& ty = m_Storyboard.FindOrAddTrack(cardNames[i], UIAnimProp::TranslateY);
                ty.SetKeyframe(0.0f, 34.0f + 8.0f * static_cast<float>(i));
                ty.SetKeyframe(startT, 34.0f + 8.0f * static_cast<float>(i));
                ty.SetKeyframe(endT, 0.0f, UIEasing::EaseOutCubic);
                auto& op = m_Storyboard.FindOrAddTrack(cardNames[i], UIAnimProp::Opacity);
                op.SetKeyframe(0.0f, 0.0f);
                op.SetKeyframe(startT, 0.0f);
                op.SetKeyframe(endT, 1.0f, UIEasing::EaseOutCubic);
            }
            auto& tf = m_Storyboard.FindOrAddTrack("FooterBar", UIAnimProp::Opacity);
            tf.SetKeyframe(0.0f, 0.0f);
            tf.SetKeyframe(0.45f, 0.0f);
            tf.SetKeyframe(0.90f, 1.0f, UIEasing::EaseOutCubic);
            m_Storyboard.CurrentTime = 1.0f;
        }
        else if (templateIndex == 3)
        {
            // AAA Settings bindings & crisp staggered entrance
            m_Storyboard.Name = "SettingsIntro";
            m_DataContext.Set("ScreenTitle", "SETTINGS");
            m_DataContext.Set("PlayerName", "Vanguard_07");
            m_DataContext.Set("Volume", "0.78");
            m_DataContext.Set("Quality", "1.00");
            m_DataContext.Set("Version", "DX12 / VK");

            auto& t1 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::TranslateY);
            t1.SetKeyframe(0.0f, -18.0f);
            t1.SetKeyframe(0.45f, 0.0f, UIEasing::EaseOutCubic);
            auto& t2 = m_Storyboard.FindOrAddTrack("Header", UIAnimProp::Opacity);
            t2.SetKeyframe(0.0f, 0.15f);
            t2.SetKeyframe(0.40f, 1.0f, UIEasing::EaseOutCubic);
            auto& t3 = m_Storyboard.FindOrAddTrack("CategoryRail", UIAnimProp::TranslateX);
            t3.SetKeyframe(0.0f, -24.0f);
            t3.SetKeyframe(0.55f, 0.0f, UIEasing::EaseOutCubic);
            auto& t4 = m_Storyboard.FindOrAddTrack("ControlsGrid", UIAnimProp::Opacity);
            t4.SetKeyframe(0.0f, 0.0f);
            t4.SetKeyframe(0.18f, 0.0f);
            t4.SetKeyframe(0.75f, 1.0f, UIEasing::EaseOutCubic);
            m_Storyboard.CurrentTime = 1.0f;
        }
        ApplyDataContext();
        RefreshStoryboardSelector();
        RebuildDataPanel();
    }

    void UIEditorWorkspace::ReplayIntroAnimation()
    {
        if (!m_DocRoot || m_Storyboard.Tracks.empty()) return;
        m_Storyboard.Loop = false;
        m_Storyboard.CurrentTime = 0.0f;
        EvaluateStoryboardAt(0.0f);
        m_Storyboard.Play();
        if (m_AnimPlayBtn) { m_AnimPlayBtn->Icon = EditorIcon::Pause; m_AnimPlayBtn->Active = true; }
        if (m_AnimLoopBtn) { m_AnimLoopBtn->Active = false; }
    }

    void UIEditorWorkspace::ShowPreviewToast(const std::string& msg, const UIColor& accent)
    {
        if (m_PreviewToastLabel) m_PreviewToastLabel->Text = msg;
        if (m_PreviewToastAccent) m_PreviewToastAccent->InlineStyle.FillColor = accent;
        if (m_PreviewToastBox)
        {
            m_PreviewToastBox->Visible = true;
            m_PreviewToastBox->Opacity = 1.0f;
            m_PreviewToastBox->Margin = m_FullscreenPreview
                ? UIThickness{ 0.0f, 0.0f, 18.0f, 78.0f }
                : UIThickness{ 0.0f, 0.0f, 18.0f, 36.0f };
        }
        m_PreviewToastTimer = 2.4f;
        SetStatus(msg);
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
        if (isPlay)
        {
            ReplayIntroAnimation();
            SetStatus("Play mode: click cards, tabs, buttons & controls — press F5 for Fullscreen.");
        }
        else
        {
            m_Storyboard.Pause();
            if (m_AnimPlayBtn) { m_AnimPlayBtn->Icon = EditorIcon::Play; m_AnimPlayBtn->Active = false; }
            if (!m_Storyboard.Tracks.empty())
                EvaluateStoryboardAt(std::min(1.0f, m_Storyboard.Duration));
            SetStatus("Design mode: click to select, drag handles to resize.");
        }
    }

    void UIEditorWorkspace::SetFullscreenPreview(bool enabled)
    {
        if (enabled == m_FullscreenPreview)
            return;
        m_FullscreenPreview = enabled;
        if (m_FullscreenBtn)
            m_FullscreenBtn->StyleVariant = enabled ? "primary" : "";

        if (enabled)
        {
            m_PreFullscreenViewMode = m_ViewMode;
            m_ViewMode = EditorViewMode::Play;
            if (m_PlayBtn) { m_PlayBtn->SetText("Stop"); m_PlayBtn->StyleVariant = "primary"; }
            if (m_StageInteraction) m_StageInteraction->Visible = false;

            if (m_DocHost) m_DocHost->ClearChildren();
            if (m_FullscreenHost)
            {
                m_FullscreenHost->ClearChildren();
                if (m_DocRoot)
                    m_FullscreenHost->AddChild(m_DocRoot);
            }
            if (m_RootDock) m_RootDock->Visible = false;
            if (m_FullscreenOverlay) m_FullscreenOverlay->Visible = true;
            if (UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent())
                ctx->SetFocus(this);
            ReplayIntroAnimation();
            SetStatus("Fullscreen Live Preview active (Esc to exit, F11 for OS fullscreen).");
        }
        else
        {
            m_Storyboard.Pause();
            if (m_AnimPlayBtn) { m_AnimPlayBtn->Icon = EditorIcon::Play; m_AnimPlayBtn->Active = false; }
            if (!m_Storyboard.Tracks.empty())
                EvaluateStoryboardAt(std::min(1.0f, m_Storyboard.Duration));

            if (m_FullscreenHost) m_FullscreenHost->ClearChildren();
            if (m_FullscreenOverlay) m_FullscreenOverlay->Visible = false;
            if (m_RootDock) m_RootDock->Visible = true;
            if (m_DocHost)
            {
                m_DocHost->ClearChildren();
                if (m_DocRoot)
                    m_DocHost->AddChild(m_DocRoot);
            }
            SetViewMode(m_PreFullscreenViewMode == EditorViewMode::Play ? EditorViewMode::Design : m_PreFullscreenViewMode);
        }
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
        if (m_DocHost) m_DocHost->ClearChildren();
        if (m_FullscreenHost) m_FullscreenHost->ClearChildren();
        if (m_DocRoot)
        {
            if (m_FullscreenPreview && m_FullscreenHost)
                m_FullscreenHost->AddChild(m_DocRoot);
            else if (m_DocHost)
                m_DocHost->AddChild(m_DocRoot);
        }
        if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get()))
            ov->SetDocRoot(m_DocRoot.get());
        BindTemplateInteractions();
        SelectElement(m_DocRoot.get());
        RefreshCodeView();
    }

    void UIEditorWorkspace::SelectHytaleSlot(int slotIndex, bool triggerAction)
    {
        if (!m_DocRoot || slotIndex < 0 || slotIndex >= 9) return;
        m_ActiveHotbarSlot = slotIndex;
        static constexpr const char* kSlotNames[9] = {
            "Slot1", "Slot2", "Slot3", "Slot4", "Slot5", "Slot6", "Slot7", "Slot8", "Slot9"
        };
        static constexpr const char* kItemTitles[9] = {
            "Sunblade  (1 / 9)",
            "Hunter's Longbow  (2 / 9)",
            "Cobalt Pickaxe  (3 / 9)",
            "Arcane Staff  (4 / 9)",
            "Oak Tower Shield  (5 / 9)",
            "Crimson Elixir  (6 / 9)",
            "Roasted Venison  (7 / 9)",
            "Dungeon Torch  (8 / 9)",
            "Emerald Turf Block  (9 / 9)"
        };
        for (int i = 0; i < 9; ++i)
        {
            if (UIElement* slot = UIDataContext::FindByName(m_DocRoot.get(), kSlotNames[i]))
            {
                const bool active = (i == slotIndex);
                slot->InlineStyle.FillColor       = active ? UIColor{ 0.173f, 0.137f, 0.078f, 0.92f } : UIColor{ 0.086f, 0.110f, 0.149f, 0.87f };
                slot->InlineStyle.FillColorBottom = active ? UIColor{ 0.090f, 0.071f, 0.039f, 0.95f } : UIColor{ 0.055f, 0.071f, 0.102f, 0.91f };
                slot->InlineStyle.UseGradient     = true;
                slot->InlineStyle.BorderColor     = active ? UIColor{ 0.965f, 0.800f, 0.357f, 1.0f } : UIColor{ 0.306f, 0.357f, 0.431f, 1.0f };
                slot->InlineStyle.BorderThickness = active ? 2.2f : 1.3f;
                slot->InlineStyle.ShadowColor     = active ? UIColor{ 0.965f, 0.800f, 0.357f, 0.50f } : UIColor{ 0.0f, 0.0f, 0.0f, 0.0f };
                slot->InlineStyle.ShadowBlur      = active ? 12.0f : 0.0f;
                slot->InlineStyle.ShadowOffset    = { 0.0f, 0.0f };
            }
        }
        m_DataContext.Set("ActiveItem", kItemTitles[slotIndex]);
        if (auto* lbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), "ActiveItemLabel")))
            lbl->Text = kItemTitles[slotIndex];

        if (triggerAction)
        {
            if (slotIndex == 5) // Health Potion -> heal HP!
            {
                m_HpTarget = std::min(1.0f, m_HpTarget + 0.14f);
                m_VitalsAnimating = true;
                ShowPreviewToast("Used Crimson Elixir (+70 HP)", { 0.92f, 0.24f, 0.31f, 1.0f });
            }
            else if (slotIndex == 6) // Food -> restore Stamina!
            {
                m_StamTarget = std::min(1.0f, m_StamTarget + 0.20f);
                m_VitalsAnimating = true;
                ShowPreviewToast("Ate Roasted Venison (+20 Stamina)", { 0.95f, 0.72f, 0.19f, 1.0f });
            }
            else if (slotIndex == 3) // Arcane Staff -> cast spell (uses Mana, slight boost if empty)
            {
                m_ManaTarget = (m_ManaTarget > 0.18f) ? (m_ManaTarget - 0.16f) : 0.92f;
                m_VitalsAnimating = true;
                ShowPreviewToast("Cast Arcane Bolt (-16% Mana)", { 0.22f, 0.74f, 0.97f, 1.0f });
            }
            else if (slotIndex == 0 || slotIndex == 1) // Sword / Bow -> swing/draw
            {
                m_StamTarget = (m_StamTarget > 0.15f) ? (m_StamTarget - 0.10f) : 0.85f;
                m_VitalsAnimating = true;
            }
        }
    }

    void UIEditorWorkspace::SetPreviewScaleMode(bool autoScale, float scaleMultiplier)
    {
        if (!m_FullscreenScaleBox) return;
        m_FullscreenScaleBox->AutoScale = autoScale;
        m_FullscreenScaleBox->ScaleMultiplier = std::clamp(scaleMultiplier, 0.5f, 3.0f);
        if (autoScale)
            ShowPreviewToast("UI Scale: Auto (scales smoothly for 1080p / 1440p / 4K)", { 0.216f, 0.580f, 1.0f, 1.0f });
        else
            ShowPreviewToast("UI Scale: " + std::to_string(static_cast<int>(std::round(scaleMultiplier * 100.0f))) + "%", { 0.216f, 0.580f, 1.0f, 1.0f });
    }

    void UIEditorWorkspace::TransitionMinecraftHeroArt(const std::string& nextSrc, const UIColor& nextTint)
    {
        if (!m_DocRoot) return;
        auto* front = dynamic_cast<UIImage*>(UIDataContext::FindByName(m_DocRoot.get(), "HeroArt"));
        auto* back  = dynamic_cast<UIImage*>(UIDataContext::FindByName(m_DocRoot.get(), "HeroArtBack"));
        if (!front) return;

        if (back)
        {
            back->SetSource(front->GetSource());
            back->Tint = front->Tint;
            back->Opacity = 1.0f;
        }
        front->SetSource(nextSrc);
        front->Tint = nextTint;
        front->Opacity = 0.0f;
        front->RenderTransform.Scale = { 1.06f, 1.06f };
        m_HeroFadeT = 0.0f;
        m_HeroFadeAnimating = true;
    }

    void UIEditorWorkspace::SelectMinecraftEdition(int editionIndex)
    {
        if (!m_DocRoot || editionIndex < 0 || editionIndex >= 5) return;
        m_ActiveMcEdition = editionIndex;
        static constexpr const char* kNavIds[5] = { "NavNews", "NavJava", "NavWindows", "NavDungeons", "NavLegends" };
        static constexpr const char* kBarIds[5] = { "NavNewsBar", "NavJavaBar", "NavWindowsBar", "NavDungeonsBar", "NavLegendsBar" };
        struct EditionInfo
        {
            const char* TopTitle;
            const char* LogoSub;
            const char* HeroSrc;
            UIColor HeroTint;
            const char* IconSrc;
            const char* VerName;
            const char* VerNum;
            const char* PlayLabel;
        };
        static constexpr EditionInfo kEditions[5] = {
            { "MINECRAFT NEWS & UPDATES", "SPRING DROP",    "assets/templates/hytale_world.jpg",     { 1.00f, 1.00f, 1.00f, 1.0f }, "assets/templates/mc_grass.png",    "Community Feed",  "March 2026",     "READ" },
            { "MINECRAFT: JAVA EDITION",  "JAVA EDITION",   "assets/templates/minecraft_keyart.jpg", { 1.00f, 1.00f, 1.00f, 1.0f }, "assets/templates/mc_grass.png",    "Latest release",  "1.21.4",         "PLAY" },
            { "MINECRAFT FOR WINDOWS",    "BEDROCK EDITION","assets/templates/hytale_world.jpg",     { 1.00f, 0.93f, 0.80f, 1.0f }, "assets/templates/mc_bedrock.png",  "Bedrock Release", "1.21.60",        "PLAY" },
            { "MINECRAFT DUNGEONS",       "DUNGEONS",       "assets/templates/fantasy_backdrop.jpg", { 0.96f, 0.84f, 0.92f, 1.0f }, "assets/templates/mc_dungeons.png", "Ultimate Edition","1.17.0.0",       "PLAY" },
            { "MINECRAFT LEGENDS",        "LEGENDS",        "assets/templates/minecraft_keyart.jpg", { 0.78f, 0.88f, 1.00f, 1.0f }, "assets/templates/mc_legends.png",  "Deluxe Edition",  "1.18.2546",      "PLAY" }
        };

        for (int i = 0; i < 5; ++i)
        {
            const bool active = (i == editionIndex);
            if (UIElement* row = UIDataContext::FindByName(m_DocRoot.get(), kNavIds[i]))
            {
                row->InlineStyle.FillColor = active ? UIColor{ 0.169f, 0.176f, 0.184f, 1.0f } : UIColor{ 0.114f, 0.118f, 0.118f, 1.0f };
                row->HoverFillColor        = active ? UIColor{ 0.192f, 0.200f, 0.212f, 1.0f } : UIColor{ 0.149f, 0.157f, 0.169f, 1.0f };
            }
            if (UIElement* bar = UIDataContext::FindByName(m_DocRoot.get(), kBarIds[i]))
                bar->InlineStyle.FillColor = active ? UIColor{ 0.0f, 0.659f, 0.329f, 1.0f } : UIColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        }

        const EditionInfo& ed = kEditions[editionIndex];
        TransitionMinecraftHeroArt(ed.HeroSrc, ed.HeroTint);
        if (auto* vIcon = dynamic_cast<UIImage*>(UIDataContext::FindByName(m_DocRoot.get(), "VersionIcon")))
            vIcon->SetSource(ed.IconSrc);
        if (auto* topLbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), "TopGameTitle")))
            topLbl->Text = ed.TopTitle;
        if (auto* subLbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), "LogoSub")))
            subLbl->Text = ed.LogoSub;
        if (auto* playBtn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), "PlayBtn")))
            if (!m_LaunchAnimActive) playBtn->SetText(ed.PlayLabel);
        m_DataContext.Set("VersionName", ed.VerName);
        m_DataContext.Set("VersionNumber", ed.VerNum);
        ApplyDataContext();
        ShowPreviewToast(std::string("Switched to ") + ed.TopTitle, { 0.0f, 0.66f, 0.33f, 1.0f });
    }

    void UIEditorWorkspace::SelectMinecraftSubTab(int tabIndex)
    {
        if (!m_DocRoot || tabIndex < 0 || tabIndex >= 5) return;
        m_ActiveMcSubTab = tabIndex;
        static constexpr const char* kLblIds[5]  = { "TabPlayLbl", "TabInstLbl", "TabRealmsLbl", "TabSkinsLbl", "TabNotesLbl" };
        static constexpr const char* kLineIds[5] = { "TabPlayLine", "TabInstLine", "TabRealmsLine", "TabSkinsLine", "TabNotesLine" };
        for (int i = 0; i < 5; ++i)
        {
            const bool active = (i == tabIndex);
            if (auto* lbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), kLblIds[i])))
            {
                lbl->FontName = active ? "Bold" : "SemiBold";
                lbl->InlineStyle.TextColor = active ? UIColor{ 1.0f, 1.0f, 1.0f, 1.0f } : UIColor{ 0.702f, 0.718f, 0.741f, 1.0f };
            }
            if (UIElement* line = UIDataContext::FindByName(m_DocRoot.get(), kLineIds[i]))
                line->InlineStyle.FillColor = active ? UIColor{ 0.0f, 0.659f, 0.329f, 1.0f } : UIColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        }
    }

    void UIEditorWorkspace::SelectOmbrasCard(int cardIndex, bool animateMood)
    {
        if (!m_DocRoot || cardIndex < 0 || cardIndex >= 4) return;
        m_ActiveOmbrasCard = cardIndex;

        struct OmbrasPreset
        {
            const char* CardId;
            const char* TitleId;
            const char* DivId;
            const char* NumId;
            const char* ClassTitle;
            const char* Lore;
            UIColor BorderCol;
            UIColor GlowCol;
            UIColor TintTop;
            UIColor TintBot;
            UIColor BgImageTint;
        };
        static constexpr OmbrasPreset kCards[4] = {
            { "Card1", "Card1Title", "Card1Div", "Card1Num",
              "DESPAIR  -  ASHEN PALADIN",
              "Oathbound guardian of the drowned cathedral  |  Vanguard",
              { 0.604f, 0.706f, 0.831f, 1.0f }, { 0.478f, 0.651f, 0.839f, 0.38f },
              { 0.035f, 0.059f, 0.090f, 0.30f }, { 0.027f, 0.043f, 0.063f, 0.68f }, { 0.94f, 0.98f, 1.00f, 1.0f } },
            { "Card2", "Card2Title", "Card2Div", "Card2Num",
              "FEAR  -  SHADOW RANGER",
              "Silent stalker of the cindermist spires  |  Assassin",
              { 0.882f, 0.643f, 0.420f, 1.0f }, { 0.859f, 0.549f, 0.282f, 0.36f },
              { 0.118f, 0.055f, 0.024f, 0.36f }, { 0.059f, 0.027f, 0.016f, 0.72f }, { 1.00f, 0.88f, 0.76f, 1.0f } },
            { "Card3", "Card3Title", "Card3Div", "Card3Num",
              "REGRET  -  SOUL NECROMANCER",
              "Keeper of spectral echoes beneath the veil  |  Arcanist",
              { 0.424f, 0.816f, 0.761f, 1.0f }, { 0.294f, 0.741f, 0.678f, 0.36f },
              { 0.020f, 0.094f, 0.090f, 0.36f }, { 0.012f, 0.047f, 0.051f, 0.72f }, { 0.80f, 1.00f, 0.96f, 1.0f } },
            { "Card4", "Card4Title", "Card4Div", "Card4Num",
              "GREED  -  BLOOD ORACLE",
              "Sovereign of gilded relics and eclipse rites  |  Warlock",
              { 0.839f, 0.463f, 0.545f, 1.0f }, { 0.788f, 0.322f, 0.435f, 0.38f },
              { 0.118f, 0.027f, 0.055f, 0.38f }, { 0.055f, 0.016f, 0.031f, 0.74f }, { 1.00f, 0.82f, 0.87f, 1.0f } }
        };

        static constexpr const char* kImgIds[4] = { "Card1Img", "Card2Img", "Card3Img", "Card4Img" };
        for (int i = 0; i < 4; ++i)
        {
            const bool active = (i == cardIndex);
            const auto& p = kCards[i];
            if (UIElement* card = UIDataContext::FindByName(m_DocRoot.get(), p.CardId))
            {
                card->InlineStyle.BorderColor     = active ? p.BorderCol : UIColor{ 0.275f, 0.349f, 0.439f, 0.72f };
                card->InlineStyle.BorderThickness = active ? 2.0f : 1.5f;
                card->InlineStyle.ShadowColor     = active ? p.GlowCol : UIColor{ 0.0f, 0.0f, 0.0f, 0.0f };
                card->InlineStyle.ShadowBlur      = active ? 20.0f : 0.0f;
                card->InlineStyle.ShadowOffset    = { 0.0f, 0.0f };
                card->Opacity                     = 1.0f;
                card->RenderTransform.Translate.y = active ? -6.0f : 0.0f;
            }
            if (auto* img = dynamic_cast<UIImage*>(UIDataContext::FindByName(m_DocRoot.get(), kImgIds[i])))
                img->Tint = active ? UIColor{ 1.0f, 1.0f, 1.0f, 1.0f } : UIColor{ 0.706f, 0.745f, 0.792f, 1.0f };
            if (auto* t = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), p.TitleId)))
                t->InlineStyle.TextColor = active ? UIColor{ 0.949f, 0.969f, 0.996f, 1.0f } : UIColor{ 0.714f, 0.761f, 0.824f, 1.0f };
            if (UIElement* div = UIDataContext::FindByName(m_DocRoot.get(), p.DivId))
                div->InlineStyle.FillColor = active ? UIColor{ p.BorderCol.r, p.BorderCol.g, p.BorderCol.b, 0.65f } : UIColor{ 0.392f, 0.471f, 0.557f, 0.27f };
            if (auto* num = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), p.NumId)))
                num->InlineStyle.TextColor = active ? p.BorderCol : UIColor{ 0.435f, 0.502f, 0.588f, 1.0f };
        }

        const auto& sel = kCards[cardIndex];
        m_DataContext.Set("SelectedClass", sel.ClassTitle);
        m_DataContext.Set("SelectedLore", sel.Lore);
        ApplyDataContext();

        if (UIElement* enterBtn = UIDataContext::FindByName(m_DocRoot.get(), "EnterBtn"))
        {
            enterBtn->InlineStyle.BorderColor = sel.BorderCol;
            enterBtn->InlineStyle.ShadowColor = sel.GlowCol;
            enterBtn->InlineStyle.ShadowOffset = { 0.0f, 0.0f };
        }

        m_OmbrasTintTargetTop = sel.TintTop;
        m_OmbrasTintTargetBot = sel.TintBot;
        m_OmbrasBgTintTarget  = sel.BgImageTint;
        if (animateMood)
        {
            m_OmbrasMoodAnimating = true;
        }
        else
        {
            m_OmbrasTintCurTop = sel.TintTop;
            m_OmbrasTintCurBot = sel.TintBot;
            m_OmbrasBgTintCur  = sel.BgImageTint;
            if (UIElement* tintBox = UIDataContext::FindByName(m_DocRoot.get(), "BackdropTint"))
            {
                tintBox->InlineStyle.FillColor = sel.TintTop;
                tintBox->InlineStyle.FillColorBottom = sel.TintBot;
                tintBox->InlineStyle.UseGradient = true;
            }
            if (auto* bgImg = dynamic_cast<UIImage*>(UIDataContext::FindByName(m_DocRoot.get(), "CathedralBackdrop")))
                bgImg->Tint = sel.BgImageTint;
        }
    }

    void UIEditorWorkspace::SelectSettingsPage(int pageIndex)
    {
        if (!m_DocRoot || pageIndex < 0 || pageIndex >= 4) return;
        m_ActiveSettingsPage = pageIndex;
        static constexpr const char* kNavIds[4]  = { "NavVideo", "NavAudio", "NavControls", "NavInterface" };
        static constexpr const char* kBarIds[4]  = { "NavVideoBar", "NavAudioBar", "NavControlsBar", "NavInterfaceBar" };
        static constexpr const char* kIconIds[4] = { "NavVideoIcon", "NavAudioIcon", "NavControlsIcon", "NavInterfaceIcon" };
        static constexpr const char* kLblIds[4]  = { "NavVideoLbl", "NavAudioLbl", "NavControlsLbl", "NavInterfaceLbl" };
        static constexpr const char* kPageIds[4] = { "PageVideo", "PageAudio", "PageControls", "PageInterface" };

        const UIColor accent{ 1.0f, 0.275f, 0.333f, 1.0f }; // #FF4655
        for (int i = 0; i < 4; ++i)
        {
            const bool active = (i == pageIndex);
            if (UIElement* row = UIDataContext::FindByName(m_DocRoot.get(), kNavIds[i]))
                row->InlineStyle.FillColor = active ? UIColor{ 0.098f, 0.118f, 0.153f, 1.0f } : UIColor{ 0.067f, 0.078f, 0.102f, 1.0f };
            if (UIElement* bar = UIDataContext::FindByName(m_DocRoot.get(), kBarIds[i]))
                bar->InlineStyle.FillColor = active ? accent : UIColor{ 0.0f, 0.0f, 0.0f, 0.0f };
            if (auto* ic = dynamic_cast<UIIcon*>(UIDataContext::FindByName(m_DocRoot.get(), kIconIds[i])))
            {
                ic->Color = active ? accent : UIColor{ 0.490f, 0.525f, 0.588f, 1.0f };
                ic->UseCustomColor = true;
            }
            if (auto* lbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), kLblIds[i])))
            {
                lbl->FontName = active ? "Bold" : "SemiBold";
                lbl->InlineStyle.TextColor = active ? UIColor{ 0.965f, 0.969f, 0.980f, 1.0f } : UIColor{ 0.604f, 0.639f, 0.702f, 1.0f };
            }
            if (UIElement* page = UIDataContext::FindByName(m_DocRoot.get(), kPageIds[i]))
                page->Visibility = active ? UIVisibility::Visible : UIVisibility::Collapsed;
        }
    }

    void UIEditorWorkspace::SelectSettingsPreset(int presetIndex)
    {
        if (!m_DocRoot || presetIndex < 0 || presetIndex >= 4) return;
        m_ActiveSettingsPreset = presetIndex;
        static constexpr const char* kBtnIds[4] = { "PresetLow", "PresetMed", "PresetHigh", "PresetUltra" };
        struct PresetCfg
        {
            const char* Banner;
            float QualityFrac;
            const char* QualityText;
            float VramFrac;
            const char* VramText;
            const char* PerfText;
            bool Bloom;
            bool Rt;
        };
        static constexpr PresetCfg kPresets[4] = {
            { "PRESET  //  LOW",    0.65f, "65%  |  1664 x 936",   0.28f, "2.2 / 8.0 GB", "288 FPS  |  3.5 MS", false, false },
            { "PRESET  //  MEDIUM", 0.80f, "80%  |  2048 x 1152",  0.40f, "3.2 / 8.0 GB", "210 FPS  |  4.7 MS", true,  false },
            { "PRESET  //  HIGH",   0.92f, "92%  |  2355 x 1324",  0.50f, "4.0 / 8.0 GB", "168 FPS  |  5.9 MS", true,  false },
            { "PRESET  //  ULTRA",  1.00f, "100%  |  2560 x 1440", 0.58f, "4.6 / 8.0 GB", "144 FPS  |  6.8 MS", true,  true  }
        };

        for (int i = 0; i < 4; ++i)
        {
            const bool active = (i == presetIndex);
            if (auto* btn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), kBtnIds[i])))
            {
                btn->FontName                = active ? "Bold" : "SemiBold";
                btn->InlineStyle.FillColor   = active ? UIColor{ 0.965f, 0.969f, 0.980f, 1.0f } : UIColor{ 0.102f, 0.118f, 0.149f, 1.0f };
                btn->HoverFillColor          = active ? UIColor{ 1.0f, 1.0f, 1.0f, 1.0f }       : UIColor{ 0.145f, 0.169f, 0.212f, 1.0f };
                btn->PressFillColor          = active ? UIColor{ 0.863f, 0.878f, 0.910f, 1.0f } : UIColor{ 0.078f, 0.090f, 0.118f, 1.0f };
                btn->InlineStyle.BorderColor = active ? UIColor{ 0.965f, 0.969f, 0.980f, 1.0f } : UIColor{ 0.165f, 0.188f, 0.239f, 1.0f };
                btn->InlineStyle.TextColor   = active ? UIColor{ 0.055f, 0.063f, 0.075f, 1.0f } : UIColor{ 0.596f, 0.635f, 0.702f, 1.0f };
            }
        }

        const auto& cfg = kPresets[presetIndex];
        if (auto* lbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), "ActivePresetLabel")))
            lbl->Text = cfg.Banner;
        if (auto* qb = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(m_DocRoot.get(), "QualityBar")))
        {
            qb->SetFraction(cfg.QualityFrac);
            qb->SetOverlayText(cfg.QualityText);
        }
        if (auto* vb = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(m_DocRoot.get(), "VramBar")))
            vb->SetFraction(cfg.VramFrac);
        if (auto* vt = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), "VramText")))
            vt->Text = cfg.VramText;
        if (auto* pr = dynamic_cast<UILabel*>(UIDataContext::FindByName(m_DocRoot.get(), "PerfReadout")))
            pr->Text = cfg.PerfText;
        if (auto* bl = dynamic_cast<UIToggleSwitch*>(UIDataContext::FindByName(m_DocRoot.get(), "BloomToggle")))
            bl->SetChecked(cfg.Bloom, false);
        if (auto* rt = dynamic_cast<UIToggleSwitch*>(UIDataContext::FindByName(m_DocRoot.get(), "RtToggle")))
            rt->SetChecked(cfg.Rt, false);
        m_DataContext.Set("Quality", std::to_string(cfg.QualityFrac));
    }

    void UIEditorWorkspace::BindTemplateInteractions()
    {
        if (!m_DocRoot) return;

        auto bindClick = [](UIElement* el, std::function<void()> fn)
        {
            if (!el) return;
            el->Interactive = true;
            el->HitTestMode = UIHitTestMode::Self;
            el->OnMouseDown = [](const UIPointerEvent& e) { return e.Button == UIMouseButton::Left; };
            el->OnMouseUp = [el, action = std::move(fn)](const UIPointerEvent& e)
            {
                if (e.Button == UIMouseButton::Left && el->GetBounds().Contains(e.Position))
                {
                    action();
                    return true;
                }
                return false;
            };
        };

        // --- Template 0: Hytale HUD (9 interactive hotbar slots) ---
        static constexpr const char* kSlotNames[9] = {
            "Slot1", "Slot2", "Slot3", "Slot4", "Slot5", "Slot6", "Slot7", "Slot8", "Slot9"
        };
        for (int i = 0; i < 9; ++i)
        {
            if (UIElement* slot = UIDataContext::FindByName(m_DocRoot.get(), kSlotNames[i]))
                bindClick(slot, [this, i]() { SelectHytaleSlot(i, true); });
        }

        // --- Template 1: Minecraft Launcher (Editions, Sub-tabs, Version cycle, Animated PLAY) ---
        static constexpr const char* kMcNavs[5] = { "NavNews", "NavJava", "NavWindows", "NavDungeons", "NavLegends" };
        for (int i = 0; i < 5; ++i)
        {
            if (UIElement* nav = UIDataContext::FindByName(m_DocRoot.get(), kMcNavs[i]))
                bindClick(nav, [this, i]() { SelectMinecraftEdition(i); });
        }
        if (UIElement* mcSettings = UIDataContext::FindByName(m_DocRoot.get(), "NavSettings"))
            bindClick(mcSettings, [this]() { ShowPreviewToast("Opened Launcher Settings", { 0.0f, 0.66f, 0.33f, 1.0f }); });

        static constexpr const char* kMcTabs[5] = { "TabPlay", "TabInst", "TabRealms", "TabSkins", "TabNotes" };
        for (int i = 0; i < 5; ++i)
        {
            if (UIElement* tab = UIDataContext::FindByName(m_DocRoot.get(), kMcTabs[i]))
                bindClick(tab, [this, i]() { SelectMinecraftSubTab(i); });
        }
        if (UIElement* verSel = UIDataContext::FindByName(m_DocRoot.get(), "VersionSelector"))
        {
            bindClick(verSel, [this]()
            {
                m_ActiveMcVersion = (m_ActiveMcVersion + 1) % 3;
                static constexpr const char* kVerNames[3] = { "Latest release", "Latest snapshot", "Fabric Loader" };
                static constexpr const char* kVerNums[3]  = { "1.21.4", "25w08a", "1.21.4-fabric" };
                m_DataContext.Set("VersionName", kVerNames[m_ActiveMcVersion]);
                m_DataContext.Set("VersionNumber", kVerNums[m_ActiveMcVersion]);
                ApplyDataContext();
                ShowPreviewToast(std::string("Installation: ") + kVerNames[m_ActiveMcVersion] + " (" + kVerNums[m_ActiveMcVersion] + ")", { 0.0f, 0.66f, 0.33f, 1.0f });
            });
        }
        if (auto* playBtn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), "PlayBtn")))
        {
            playBtn->OnClick = [this]()
            {
                if (m_LaunchAnimActive) return;
                m_LaunchAnimActive = true;
                m_LaunchProgress = 0.02f;
                ShowPreviewToast("Preparing Minecraft runtime...", { 0.0f, 0.66f, 0.33f, 1.0f });
            };
        }
        if (auto* cycleBtn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), "CycleBgBtn")))
        {
            cycleBtn->OnClick = [this]()
            {
                m_ActiveMcBgCycle = (m_ActiveMcBgCycle + 1) % 3;
                static constexpr const char* kArts[3] = {
                    "assets/templates/minecraft_keyart.jpg",
                    "assets/templates/hytale_world.jpg",
                    "assets/templates/fantasy_backdrop.jpg"
                };
                static constexpr const char* kLabels[3] = { "Overworld Key Art", "Emerald Valley", "Obsidian Stronghold" };
                TransitionMinecraftHeroArt(kArts[m_ActiveMcBgCycle]);
                ShowPreviewToast(std::string("Background: ") + kLabels[m_ActiveMcBgCycle], { 0.0f, 0.66f, 0.33f, 1.0f });
            };
        }

        // --- Template 2: Ombras Character Select (4 clickable cards + smooth mood crossfade + Enter CTA) ---
        static constexpr const char* kOmbrasCards[4] = { "Card1", "Card2", "Card3", "Card4" };
        for (int i = 0; i < 4; ++i)
        {
            if (UIElement* card = UIDataContext::FindByName(m_DocRoot.get(), kOmbrasCards[i]))
                bindClick(card, [this, i]() { SelectOmbrasCard(i, true); });
        }
        if (auto* enterBtn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), "EnterBtn")))
        {
            enterBtn->OnClick = [this]()
            {
                const std::string cls = m_DataContext.Get("SelectedClass");
                ShowPreviewToast("Entering Sanctum as " + (cls.empty() ? std::string("DESPAIR") : cls), { 0.604f, 0.706f, 0.831f, 1.0f });
            };
        }

        // --- Template 3: AAA Settings (Live Category Page Switching + Quality Presets + Apply / Reset) ---
        static constexpr const char* kSetNavs[4] = { "NavVideo", "NavAudio", "NavControls", "NavInterface" };
        for (int i = 0; i < 4; ++i)
        {
            if (UIElement* nav = UIDataContext::FindByName(m_DocRoot.get(), kSetNavs[i]))
                bindClick(nav, [this, i]() { SelectSettingsPage(i); });
        }
        static constexpr const char* kPresetBtns[4] = { "PresetLow", "PresetMed", "PresetHigh", "PresetUltra" };
        for (int i = 0; i < 4; ++i)
        {
            if (auto* btn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), kPresetBtns[i])))
            {
                btn->OnClick = [this, i]()
                {
                    SelectSettingsPreset(i);
                    static constexpr const char* kNames[4] = { "LOW", "MEDIUM", "HIGH", "ULTRA" };
                    ShowPreviewToast(std::string("Graphics preset set to ") + kNames[i], { 1.0f, 0.275f, 0.333f, 1.0f });
                };
            }
        }
        if (auto* applyBtn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), "ApplyBtn")))
        {
            applyBtn->OnClick = [this]()
            {
                ShowPreviewToast("Configuration saved & applied.", { 1.0f, 0.275f, 0.333f, 1.0f });
            };
        }
        if (auto* resetBtn = dynamic_cast<UIButton*>(UIDataContext::FindByName(m_DocRoot.get(), "ResetBtn")))
        {
            resetBtn->OnClick = [this]()
            {
                SelectSettingsPreset(3);
                if (auto* fov = dynamic_cast<UISlider*>(UIDataContext::FindByName(m_DocRoot.get(), "FovSlider"))) fov->Value = 103.0f;
                if (auto* shp = dynamic_cast<UISlider*>(UIDataContext::FindByName(m_DocRoot.get(), "SharpSlider"))) shp->Value = 0.65f;
                if (auto* hud = dynamic_cast<UISlider*>(UIDataContext::FindByName(m_DocRoot.get(), "HudScaleSlider"))) hud->Value = 1.0f;
                if (m_FullscreenScaleBox) { m_FullscreenScaleBox->AutoScale = true; m_FullscreenScaleBox->ScaleMultiplier = 1.0f; }
                if (auto* rf  = dynamic_cast<UIToggleSwitch*>(UIDataContext::FindByName(m_DocRoot.get(), "ReflexToggle"))) rf->SetChecked(true, false);
                ShowPreviewToast("Restored factory defaults.", { 0.65f, 0.70f, 0.78f, 1.0f });
            };
        }
        // Live HUD Scale slider in AAA Settings -> INTERFACE scales the live preview UI in real time!
        if (auto* hudScale = dynamic_cast<UISlider*>(UIDataContext::FindByName(m_DocRoot.get(), "HudScaleSlider")))
        {
            hudScale->OnChanged = [this](float val)
            {
                if (m_FullscreenScaleBox)
                    m_FullscreenScaleBox->ScaleMultiplier = std::clamp(val, 0.75f, 1.50f);
            };
        }
    }

    void UIEditorWorkspace::LoadTemplate(int templateIndex)
    {
        if (templateIndex < 0 || templateIndex >= static_cast<int>(std::size(kTemplates)))
            templateIndex = 0;
        if (m_TemplateDrop && m_TemplateDrop->GetSelectedIndex() != templateIndex)
            m_TemplateDrop->SetSelectedIndex(templateIndex, false);
        if (m_FullscreenTemplateDrop && m_FullscreenTemplateDrop->GetSelectedIndex() != templateIndex)
            m_FullscreenTemplateDrop->SetSelectedIndex(templateIndex, false);
        m_HasWatchedFile = false;
        m_UndoStack.clear();
        m_RedoStack.clear();
        UpdateHistoryButtons();
        m_ActiveDataSet = 0;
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
        UIDocument doc;
        if (!doc.Load(path, &err)) { SetStatus("Load failed: " + err); return false; }
        Ref<UIElement> loaded = doc.Root;
        m_CurrentPath = path;
        if (m_PathInput) m_PathInput->Text = path.string();
        std::error_code ec;
        if (std::filesystem::exists(path, ec))
        {
            m_WatchedWriteTime = std::filesystem::last_write_time(path, ec);
            m_HasWatchedFile = !ec;
        }
        m_UndoStack.clear();
        m_RedoStack.clear();
        UpdateHistoryButtons();
        AttachDocument(loaded);

        // Sidecars: timeline (.anim.json), CSS (.nstyle), design-time data (.data.json).
        int sidecars = 0;
        m_ExtraStoryboards.clear();
        m_ActiveStoryboardIdx = 0;
        if (!doc.Storyboard.Tracks.empty() || !doc.Storyboards.empty())
        {
            m_Storyboard = doc.Storyboard;
            m_Storyboard.Playing = false;
            m_ExtraStoryboards = doc.Storyboards;
            for (auto& sb : m_ExtraStoryboards) sb.Playing = false;
            ++sidecars;
        }
        RefreshStoryboardSelector();
        if (!doc.Css.empty())
        {
            m_CustomCss = doc.Css;
            if (m_CssEditor) m_CssEditor->Text = m_CustomCss;
            UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
            if (ctx && ctx->GetTheme()) ctx->GetTheme()->LoadFromCssString(m_CustomCss);
            ++sidecars;
        }
        if (!doc.SampleData.GetValues().empty() || !doc.SampleData.GetAllItems().empty())
        {
            for (const auto& [k, v] : doc.SampleData.GetValues()) m_DataContext.Set(k, v);
            for (const auto& [k, rows] : doc.SampleData.GetAllItems()) m_DataContext.SetItems(k, rows);
            ++sidecars;
        }
        ApplyDataContext();
        RebuildDataPanel();
        SetStatus("Loaded '" + path.string() + "' + " + std::to_string(sidecars) + " sidecar file(s) (hot-reload active)");
        return true;
    }

    bool UIEditorWorkspace::SaveDocument(const std::filesystem::path& path)
    {
        if (!m_DocRoot) return false;
        UIDocument doc;
        doc.Root = m_DocRoot;
        doc.Storyboard = m_Storyboard;
        doc.Storyboard.Playing = false;
        doc.Storyboards = m_ExtraStoryboards;
        for (auto& sb : doc.Storyboards) sb.Playing = false;
        doc.Css = m_CssEditor ? m_CssEditor->Text : m_CustomCss;
        for (const auto& [k, v] : m_DataContext.GetValues()) doc.SampleData.Set(k, v);
        for (const auto& [k, rows] : m_DataContext.GetAllItems()) doc.SampleData.SetItems(k, rows);
        if (doc.Save(path))
        {
            m_CurrentPath = path;
            if (m_PathInput) m_PathInput->Text = path.string();
            std::error_code ec;
            m_WatchedWriteTime = std::filesystem::last_write_time(path, ec);
            m_HasWatchedFile = !ec;
            SetStatus("Saved '" + path.string() + "' (+ .anim.json / .nstyle / .data.json)");
            if (OnDocumentSaved)
                OnDocumentSaved(path);
            return true;
        }
        SetStatus("Failed to save '" + path.string() + "'");
        return false;
    }

    bool UIEditorWorkspace::CookDocument(const std::filesystem::path& nuibPath)
    {
        if (!m_DocRoot) return false;
        UIDocument doc;
        doc.Root = m_DocRoot;
        doc.Storyboard = m_Storyboard;
        doc.Storyboard.Playing = false;
        doc.Storyboards = m_ExtraStoryboards;
        for (auto& sb : doc.Storyboards) sb.Playing = false;
        doc.Css = m_CssEditor ? m_CssEditor->Text : m_CustomCss;
        for (const auto& [k, v] : m_DataContext.GetValues()) doc.SampleData.Set(k, v);
        for (const auto& [k, rows] : m_DataContext.GetAllItems()) doc.SampleData.SetItems(k, rows);

        std::vector<uint8_t> bytes;
        if (!doc.CookToBinary(bytes, true)) return false;
        std::ofstream out(nuibPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) { SetStatus("Could not write '" + nuibPath.string() + "'"); return false; }
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        SetStatus("Cooked v2 bundle '" + nuibPath.string() + "' (" + std::to_string(bytes.size()) + " bytes)");
        return out.good();
    }

    void UIEditorWorkspace::UpdateHistoryButtons()
    {
        if (m_UndoBtn)
        {
            m_UndoBtn->SetEnabled(!m_UndoStack.empty());
            m_UndoBtn->Tooltip = m_UndoStack.empty()
                ? "Undo (nothing to undo)"
                : ("Undo (" + std::to_string(m_UndoStack.size()) + (m_UndoStack.size() == 1 ? " step" : " steps") + ") - Ctrl+Z");
        }
        if (m_RedoBtn)
        {
            m_RedoBtn->SetEnabled(!m_RedoStack.empty());
            m_RedoBtn->Tooltip = m_RedoStack.empty()
                ? "Redo (nothing to redo)"
                : ("Redo (" + std::to_string(m_RedoStack.size()) + (m_RedoStack.size() == 1 ? " step" : " steps") + ") - Ctrl+Y");
        }
    }

    void UIEditorWorkspace::PushUndoSnapshot()
    {
        if (!m_DocRoot) return;
        m_UndoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        if (m_UndoStack.size() > 40) m_UndoStack.erase(m_UndoStack.begin());
        m_RedoStack.clear();
        UpdateHistoryButtons();
        if (OnModified)
            OnModified();
    }

    void UIEditorWorkspace::Undo()
    {
        if (m_UndoStack.empty() || !m_DocRoot) return;
        m_RedoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        const std::string snap = std::move(m_UndoStack.back());
        m_UndoStack.pop_back();
        if (Ref<UIElement> restored = UIMarkup::LoadXmlString(snap)) AttachDocument(restored);
        UpdateHistoryButtons();
        SetStatus("Undo");
    }

    void UIEditorWorkspace::Redo()
    {
        if (m_RedoStack.empty() || !m_DocRoot) return;
        m_UndoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        const std::string snap = std::move(m_RedoStack.back());
        m_RedoStack.pop_back();
        if (Ref<UIElement> restored = UIMarkup::LoadXmlString(snap)) AttachDocument(restored);
        UpdateHistoryButtons();
        SetStatus("Redo");
    }

    bool UIEditorWorkspace::OnKeyDown(const UIKeyEvent& e)
    {
        const UIKey key = static_cast<UIKey>(e.KeyCode);
        const bool ctrl = (e.Modifiers & UIMod::Ctrl) != 0;
        if (key == UIKey::F5) { SetFullscreenPreview(!m_FullscreenPreview); return true; }
        if (key == UIKey::Escape)
        {
            if (m_FullscreenPreview) { SetFullscreenPreview(false); return true; }
            if (m_ViewMode == EditorViewMode::Play) { SetViewMode(EditorViewMode::Design); return true; }
        }
        if (m_FullscreenPreview || m_ViewMode == EditorViewMode::Play)
        {
            if (key >= UIKey::D1 && key <= UIKey::D9 && m_CurrentTemplate == 0)
            {
                SelectHytaleSlot(static_cast<int>(key) - static_cast<int>(UIKey::D1), true);
                return true;
            }
            return UIElement::OnKeyDown(e);
        }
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
        RebuildInteractivityPanel();
        if (m_ResourcesPopulated)
            RebuildResourcesPanel(false);
    }

    void UIEditorWorkspace::SetLightTheme(bool light)
    {
        m_LightTheme = light;
        if (m_ThemeBtn) m_ThemeBtn->Icon = m_LightTheme ? EditorIcon::Moon : EditorIcon::Sun;
        Ref<UITheme> next = CreateStudioTheme(m_LightTheme);
        if (OnThemeChanged) OnThemeChanged(next);
        else if (UIContext* ctx = UIContext::GetCurrent()) ctx->SetTheme(next);
        if (m_ResourcesPopulated)
        {
            if (m_ThemeList) m_ThemeList->ClearChildren();
            RebuildResourcesPanel(false);
        }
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
            node.Label = (el->Name.empty() ? std::string(tag) : el->Name) + (el->Locked ? "  [Lock]" : "");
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
            auto emptyLbl = MakeUI<UILabel>("Select an element to edit its properties.", 15.0f);
            emptyLbl->InlineStyle.TextToken = "$TextMuted";
            m_InspectorList->AddChild(emptyLbl);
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

        auto tagLbl = MakeUI<UILabel>(std::string(tag), 16.5f);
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

        auto lockBtn = MakeUI<StudioIconButton>(EditorIcon::Lock, sel->Locked ? "Unlock element on canvas" : "Lock element on canvas",
            [this, weakSel]()
            {
                if (Ref<UIElement> t = weakSel.Lock())
                {
                    PushUndoSnapshot();
                    t->Locked = !t->Locked;
                    RebuildHierarchy();
                    RebuildInspector();
                    RefreshCodeView();
                }
            }, sel->Locked, 26.0f);
        lockBtn->VAlign = UIAlignment::Center;
        hdr->AddChild(lockBtn);
        m_InspectorList->AddChild(hdr);

        auto matchProp = [&](std::string_view name) -> bool
        {
            return filterLow.empty() || ToLowerStr(name).find(filterLow) != std::string::npos;
        };

        auto makeRow = [](const std::string& label, const Ref<UIElement>& control) -> Ref<UIGrid>
        {
            auto row = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(92.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 8.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(label, 16.0f);
            lbl->InlineStyle.TextToken = "$TextMuted";
            lbl->VAlign = UIAlignment::Center;
            row->AddChild(lbl);
            row->AddChild(control);
            return row;
        };

        // Wraps a property control with a Noesis-style "{}" binding button that toggles/sets {Binding Key}
        auto withBindBtn = [this, weakSel](const std::string& propName, const Ref<UIElement>& control) -> Ref<UIElement>
        {
            auto h = MakeUI<UIStackBox>(UIOrientation::Horizontal, 3.0f);
            h->WidthMode = UISizeMode::Fill;
            h->AddChild(control);
            std::string existingKey;
            if (Ref<UIElement> t = weakSel.Lock())
            {
                for (const auto& [pk, dk] : t->PropertyBindings)
                    if (pk == propName) { existingKey = dk; break; }
            }
            const bool bound = !existingKey.empty();
            auto bb = MakeUI<UIButton>("{}", [this, weakSel, propName, bound]()
            {
                Ref<UIElement> t = weakSel.Lock();
                if (!t) return;
                PushUndoSnapshot();
                if (bound)
                {
                    t->PropertyBindings.erase(std::remove_if(t->PropertyBindings.begin(), t->PropertyBindings.end(),
                        [&](const auto& kv) { return kv.first == propName; }), t->PropertyBindings.end());
                    SetStatus("Removed binding on " + propName);
                }
                else
                {
                    std::string firstKey = !m_DataContext.GetValues().empty() ? m_DataContext.GetValues().begin()->first : propName;
                    t->PropertyBindings.emplace_back(propName, firstKey);
                    ApplyDataContext();
                    SetStatus("Bound " + propName + " -> {Binding " + firstKey + "}");
                }
                RebuildInspector();
                RefreshCodeView();
            });
            bb->StyleClasses.push_back("compact");
            bb->WidthMode = UISizeMode::Fixed;
            bb->HeightMode = UISizeMode::Fixed;
            bb->FixedSize = { 26.0f, 26.0f };
            bb->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            bb->InlineStyle.BorderThickness = 1.0f;
            bb->InlineStyle.FontSize = 13.0f;
            bb->InlineStyle.FillColor = bound ? UIColor{ 0.216f, 0.580f, 1.0f, 0.24f } : UIColor{ 0.078f, 0.078f, 0.086f, 1.0f };
            bb->InlineStyle.BorderColor = bound ? UIColor{ 0.216f, 0.580f, 1.0f, 0.85f } : UIColor{ 0.220f, 0.220f, 0.239f, 1.0f };
            bb->InlineStyle.TextToken = bound ? "$Accent" : "$TextMuted";
            bb->Tooltip = bound ? ("Bound to {Binding " + existingKey + "} (click to clear)") : ("Bind " + propName + " to DataContext");
            bb->VAlign = UIAlignment::Center;
            h->AddChild(bb);
            return h;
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
                contentSec->AddContent(makeRow("Text", withBindBtn("Text", ti)));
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
        else if (auto* img = dynamic_cast<UIImage*>(sel.get()))
        {
            hasContent = true;
            auto srcIn = MakeUI<UITextInput>(img->GetSource(), "assets/...");
            srcIn->WidthMode = UISizeMode::Fill;
            srcIn->OnChanged = [weakSel](const std::string& v)
            {
                if (auto t = weakSel.Lock()) static_cast<UIImage*>(t.get())->SetSource(v);
            };
            contentSec->AddContent(makeRow("Source", withBindBtn("Src", srcIn)));
            auto stretchDrop = MakeUI<UIDropdown>(ctx,
                std::vector<std::string>{ "Fill", "Uniform", "UniformToFill", "None" },
                static_cast<int>(img->Stretch),
                [weakSel](int idx)
                {
                    if (auto t = weakSel.Lock())
                        static_cast<UIImage*>(t.get())->Stretch = static_cast<UIImageStretch>(idx);
                });
            stretchDrop->WidthMode = UISizeMode::Fill;
            contentSec->AddContent(makeRow("Stretch", stretchDrop));
        }
        else if (auto* vid = dynamic_cast<UIVideo*>(sel.get()))
        {
            hasContent = true;
            auto srcIn = MakeUI<UITextInput>(vid->GetSource(), "assets/...mp4");
            srcIn->WidthMode = UISizeMode::Fill;
            srcIn->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UIVideo*>(t.get())->SetSource(v); };
            contentSec->AddContent(makeRow("Source", srcIn));
            auto posterIn = MakeUI<UITextInput>(vid->GetPoster(), "poster.png");
            posterIn->WidthMode = UISizeMode::Fill;
            posterIn->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UIVideo*>(t.get())->SetPoster(v); };
            contentSec->AddContent(makeRow("Poster", posterIn));
            contentSec->AddContent(makeRow("Loop", MakeUI<UIToggleSwitch>("", vid->Loop,
                [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UIVideo*>(t.get())->Loop = v; })));
            contentSec->AddContent(makeRow("Playing", MakeUI<UIToggleSwitch>("", vid->Playing,
                [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UIVideo*>(t.get())->Playing = v; })));
            contentSec->AddContent(makeRow("Tint", MakeUI<UIColorEdit>(ctx, vid->Tint,
                [weakSel](const UIColor& c) { if (auto t = weakSel.Lock()) static_cast<UIVideo*>(t.get())->Tint = c; })));
        }
        else if (auto* lot = dynamic_cast<UILottie*>(sel.get()))
        {
            hasContent = true;
            auto srcIn = MakeUI<UITextInput>(lot->GetSource(), "assets/...lottie.json");
            srcIn->WidthMode = UISizeMode::Fill;
            srcIn->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UILottie*>(t.get())->SetSource(v); };
            contentSec->AddContent(makeRow("Source", srcIn));
            contentSec->AddContent(makeRow("Playing", MakeUI<UIToggleSwitch>("", lot->Playing,
                [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UILottie*>(t.get())->Playing = v; })));
            contentSec->AddContent(makeRow("Loop", MakeUI<UIToggleSwitch>("", lot->Loop,
                [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UILottie*>(t.get())->Loop = v; })));
            contentSec->AddContent(makeRow("AutoReverse", MakeUI<UIToggleSwitch>("", lot->AutoReverse,
                [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UILottie*>(t.get())->AutoReverse = v; })));
            contentSec->AddContent(makeRow("Speed", makeDrag(lot->Speed, 0.05f, 0.0f, 5.0f, "{:.2f}x",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UILottie*>(t.get())->Speed = v; })));
            contentSec->AddContent(makeRow("Resolution", makeDrag(static_cast<float>(lot->RenderResolution), 8.0f, 32.0f, 1024.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UILottie*>(t.get())->RenderResolution = static_cast<uint32_t>(std::clamp(v, 32.0f, 1024.0f)); })));
            contentSec->AddContent(makeRow("Tint", MakeUI<UIColorEdit>(ctx, lot->Tint,
                [weakSel](const UIColor& c) { if (auto t = weakSel.Lock()) static_cast<UILottie*>(t.get())->Tint = c; })));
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

        // --- 1b. Typography (Font Family + Live Specimen Preview + Size + Text Color) ---
        const bool isTextWidget =
            dynamic_cast<UILabel*>(sel.get()) != nullptr ||
            dynamic_cast<UIButton*>(sel.get()) != nullptr ||
            dynamic_cast<UITextInput*>(sel.get()) != nullptr ||
            dynamic_cast<UICheckBox*>(sel.get()) != nullptr ||
            dynamic_cast<UIBadge*>(sel.get()) != nullptr ||
            dynamic_cast<UIProgressBar*>(sel.get()) != nullptr ||
            !sel->FontName.empty();
        if ((isTextWidget && matchProp("Typography Font Family Size Text Color")) ||
            (!filterLow.empty() && matchProp("Typography Font Family")))
        {
            auto typoSec = MakeUI<UICollapsingHeader>("Typography", true);

            // Build available font list from UIFont registry (Default + registered names)
            std::vector<std::string> fontChoices{ "Default" };
            std::vector<std::string> registered = UIFont::GetRegisteredFontNames();
            if (registered.empty())
                registered = { "Regular", "SemiBold", "Bold", "Fantasy", "Pixel" };
            for (const char* preferred : { "Regular", "SemiBold", "Bold", "Fantasy", "Pixel" })
            {
                if (std::find(registered.begin(), registered.end(), preferred) != registered.end() &&
                    std::find(fontChoices.begin(), fontChoices.end(), preferred) == fontChoices.end())
                    fontChoices.push_back(preferred);
            }
            std::sort(registered.begin(), registered.end());
            for (const std::string& fn : registered)
            {
                if (std::find(fontChoices.begin(), fontChoices.end(), fn) == fontChoices.end())
                    fontChoices.push_back(fn);
            }

            int activeFontIdx = 0;
            if (!sel->FontName.empty())
            {
                auto it = std::find(fontChoices.begin(), fontChoices.end(), sel->FontName);
                if (it != fontChoices.end())
                    activeFontIdx = static_cast<int>(it - fontChoices.begin());
                else
                {
                    fontChoices.push_back(sel->FontName);
                    activeFontIdx = static_cast<int>(fontChoices.size() - 1);
                }
            }

            auto fontDrop = MakeUI<UIDropdown>(ctx, fontChoices, activeFontIdx,
                [this, weakSel, fontChoices](int idx)
                {
                    if (Ref<UIElement> t = weakSel.Lock(); t && idx >= 0 && idx < static_cast<int>(fontChoices.size()))
                    {
                        PushUndoSnapshot();
                        t->FontName = (idx == 0) ? std::string() : fontChoices[static_cast<size_t>(idx)];
                        RebuildInspector();
                        RebuildResourcesPanel();
                        RefreshCodeView();
                        SetStatus("Font set to '" + fontChoices[static_cast<size_t>(idx)] + "'");
                    }
                });
            fontDrop->Name = "FontDropdown";
            fontDrop->WidthMode = UISizeMode::Fill;
            typoSec->AddContent(makeRow("Font", fontDrop));

            // Live font face specimen rendered in the ACTUAL chosen font!
            auto previewBox = MakeUI<UIStackBox>(UIOrientation::Vertical, 2.0f);
            previewBox->WidthMode = UISizeMode::Fill;
            previewBox->DrawBackground = true;
            previewBox->InlineStyle.FillToken = "$InputBg";
            previewBox->InlineStyle.BorderToken = "$Border";
            previewBox->InlineStyle.BorderThickness = 1.0f;
            previewBox->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            previewBox->Padding = UIThickness::Symmetric(8.0f, 5.0f);
            previewBox->ClipChildren = true;
            auto previewLbl = MakeUI<UILabel>("Aa Bb Cc  0123456789", 16.5f);
            previewLbl->FontName = sel->FontName;
            previewLbl->InlineStyle.TextToken = "$Text";
            previewBox->AddChild(previewLbl);
            typoSec->AddContent(makeRow("Preview", previewBox));

            if (auto* l = dynamic_cast<UILabel*>(sel.get()))
            {
                typoSec->AddContent(makeRow("Size", makeDrag(l->FontSizeOverride, 0.5f, 0.0f, 96.0f, "{:.0f} px",
                    [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UILabel*>(t.get())->FontSizeOverride = v; })));
            }
            else
            {
                const float curFs = sel->InlineStyle.FontSize.value_or(0.0f);
                typoSec->AddContent(makeRow("Size", makeDrag(curFs, 0.5f, 0.0f, 96.0f, "{:.0f} px",
                    [weakSel](float v)
                    {
                        if (auto t = weakSel.Lock())
                        {
                            if (v > 0.5f) t->InlineStyle.FontSize = v;
                            else t->InlineStyle.FontSize.reset();
                        }
                    })));
            }

            const UIColor initTxt = sel->InlineStyle.TextColor.value_or(
                (ctx && ctx->GetTheme()) ? ctx->GetTheme()->GetToken("Text", { 0.918f, 0.918f, 0.937f, 1.0f }) : UIColor{ 0.918f, 0.918f, 0.937f, 1.0f });
            typoSec->AddContent(makeRow("Text Color", MakeUI<UIColorEdit>(ctx, initTxt, [weakSel](const UIColor& c)
            {
                if (auto t = weakSel.Lock()) { t->InlineStyle.TextToken.clear(); t->InlineStyle.TextColor = c; }
            })));

            m_InspectorList->AddChild(typoSec);
        }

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
        if (sel->GetParent() && dynamic_cast<UIGrid*>(sel->GetParent()) != nullptr && matchProp("Grid Row Column Span"))
        {
            hasLayout = true;
            auto gGrid = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 4.0f, 4.0f);
            gGrid->AutoFlow = true; gGrid->WidthMode = UISizeMode::Fill;
            auto gR = makeDrag(static_cast<float>(sel->GridRow), 0.2f, 0.0f, 32.0f, "Row {:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->GridRow = static_cast<uint32_t>(std::max(0.0f, std::round(v))); });
            auto gC = makeDrag(static_cast<float>(sel->GridColumn), 0.2f, 0.0f, 32.0f, "Col {:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->GridColumn = static_cast<uint32_t>(std::max(0.0f, std::round(v))); });
            auto gRS = makeDrag(static_cast<float>(sel->GridRowSpan), 0.2f, 1.0f, 32.0f, "RSpan {:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->GridRowSpan = static_cast<uint32_t>(std::max(1.0f, std::round(v))); });
            auto gCS = makeDrag(static_cast<float>(sel->GridColumnSpan), 0.2f, 1.0f, 32.0f, "CSpan {:.0f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->GridColumnSpan = static_cast<uint32_t>(std::max(1.0f, std::round(v))); });
            for (auto* d : { gR.get(), gC.get(), gRS.get(), gCS.get() }) d->WidthMode = UISizeMode::Fill;
            gGrid->AddChild(gR); gGrid->AddChild(gC); gGrid->AddChild(gRS); gGrid->AddChild(gCS);
            layoutSec->AddContent(makeRow("Grid Cell", gGrid));
        }
        if (matchProp("Min Size Max Size"))
        {
            hasLayout = true;
            auto mnRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            mnRow->WidthMode = UISizeMode::Fill;
            auto mnW = makeDrag(sel->MinSize.x, 1.0f, 0.0f, 2000.0f, "W {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->MinSize.x = v; });
            auto mnH = makeDrag(sel->MinSize.y, 1.0f, 0.0f, 2000.0f, "H {:.0f}", [weakSel](float v) { if (auto t = weakSel.Lock()) t->MinSize.y = v; });
            mnW->WidthMode = UISizeMode::Fill; mnH->WidthMode = UISizeMode::Fill;
            mnRow->AddChild(mnW); mnRow->AddChild(mnH);
            layoutSec->AddContent(makeRow("Min Size", mnRow));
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
        if (matchProp("Brush Fill Gradient Image"))
        {
            hasApp = true;
            const int brushMode = !sel->FillImage.empty() ? 4
                : (!sel->DrawBackground ? 0
                : (sel->UseRadialGradient ? 3
                : (sel->InlineStyle.UseGradient.value_or(false) ? 2 : 1)));
            auto brushDrop = MakeUI<UIDropdown>(ctx,
                std::vector<std::string>{ "None", "Solid Brush", "Linear Gradient", "Radial Gradient", "Image Brush" },
                brushMode,
                [this, weakSel](int idx)
                {
                    if (auto t = weakSel.Lock())
                    {
                        PushUndoSnapshot();
                        t->DrawBackground = (idx >= 1 && idx <= 3);
                        t->InlineStyle.UseGradient = (idx == 2 || idx == 3);
                        t->UseRadialGradient = (idx == 3);
                        if (idx != 4) t->FillImage.clear();
                        else if (t->FillImage.empty()) t->FillImage = "assets/templates/fantasy_backdrop.jpg";
                        if ((idx == 2 || idx == 3) && !t->InlineStyle.FillColorBottom)
                            t->InlineStyle.FillColorBottom = UIColor{ 0.12f, 0.25f, 0.48f, 1.0f };
                        RebuildInspector();
                        RefreshCodeView();
                    }
                });
            brushDrop->WidthMode = UISizeMode::Fill;
            appSec->AddContent(makeRow("Brush", brushDrop));
        }
        if (matchProp("Background Color"))
        {
            hasApp = true;
            if (!sel->FillImage.empty())
            {
                auto imgIn = MakeUI<UITextInput>(sel->FillImage, "assets/...");
                imgIn->WidthMode = UISizeMode::Fill;
                imgIn->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) t->FillImage = v; };
                appSec->AddContent(makeRow("Image", imgIn));
            }
            const UIColor initFill = sel->InlineStyle.FillColor.value_or(UIColor{ 0.169f, 0.169f, 0.180f, 1.0f });
            appSec->AddContent(makeRow("Color", MakeUI<UIColorEdit>(ctx, initFill, [weakSel](const UIColor& c)
            {
                if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.FillToken.clear(); t->InlineStyle.FillColor = c; }
            })));
            if (sel->InlineStyle.UseGradient.value_or(false) || sel->UseRadialGradient)
            {
                const UIColor initBot = sel->InlineStyle.FillColorBottom.value_or(UIColor{ 0.12f, 0.25f, 0.48f, 1.0f });
                appSec->AddContent(makeRow("Grad End", MakeUI<UIColorEdit>(ctx, initBot, [weakSel](const UIColor& c)
                {
                    if (auto t = weakSel.Lock()) { t->DrawBackground = true; t->InlineStyle.UseGradient = true; t->InlineStyle.FillColorBottom = c; }
                })));
                if (!sel->UseRadialGradient)
                {
                    appSec->AddContent(makeRow("Angle", makeDrag(sel->GradientAngle, 1.0f, -360.0f, 360.0f, "{:.0f} deg",
                        [weakSel](float v) { if (auto t = weakSel.Lock()) t->GradientAngle = v; })));
                }
            }
        }
        if (matchProp("Blend Mode"))
        {
            hasApp = true;
            auto blendDrop = MakeUI<UIDropdown>(ctx,
                std::vector<std::string>{ "Normal", "Additive", "Screen", "Multiply" },
                static_cast<int>(sel->BlendMode),
                [this, weakSel](int idx)
                {
                    if (auto t = weakSel.Lock())
                    {
                        PushUndoSnapshot();
                        t->BlendMode = static_cast<UIBlendMode>(std::clamp(idx, 0, 3));
                        RefreshCodeView();
                    }
                });
            blendDrop->WidthMode = UISizeMode::Fill;
            appSec->AddContent(makeRow("Blend Mode", blendDrop));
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

        // --- 4. Effects (Noesis Studio Blur, Vignette, Noise, Text Glow!) ---
        if (matchProp("Effects Blur Vignette Noise Glow"))
        {
            const bool anyEffectActive = sel->BlurRadius > 0.01f || sel->VignetteStrength > 0.01f || sel->NoiseAmount > 0.01f || sel->TextGlowBlur > 0.01f;
            auto fxSec = MakeUI<UICollapsingHeader>("Effects", anyEffectActive);
            fxSec->AddContent(makeRow("Blur", makeDrag(sel->BlurRadius, 0.5f, 0.0f, 96.0f, "{:.1f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->BlurRadius = v; })));
            fxSec->AddContent(makeRow("Vignette", makeDrag(sel->VignetteStrength, 0.5f, 0.0f, 64.0f, "Str {:.1f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->VignetteStrength = v; })));
            fxSec->AddContent(makeRow("Vig Size", makeDrag(sel->VignetteSize, 0.01f, 0.01f, 1.2f, "{:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->VignetteSize = v; })));
            fxSec->AddContent(makeRow("Vig Color", MakeUI<UIColorEdit>(ctx, sel->VignetteColor,
                [weakSel](const UIColor& c) { if (auto t = weakSel.Lock()) t->VignetteColor = c; })));
            fxSec->AddContent(makeRow("Noise", makeDrag(sel->NoiseAmount, 0.01f, 0.0f, 1.0f, "{:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->NoiseAmount = v; })));
            fxSec->AddContent(makeRow("Text Glow", makeDrag(sel->TextGlowBlur, 0.25f, 0.0f, 32.0f, "{:.1f} px",
                [weakSel](float v)
                {
                    if (auto t = weakSel.Lock())
                    {
                        t->TextGlowBlur = v;
                        if (v > 0.0f && t->TextGlowColor.a < 0.01f)
                            t->TextGlowColor = UIColor{ 0.60f, 0.60f, 0.75f, 0.85f };
                    }
                })));
            fxSec->AddContent(makeRow("Glow Col", MakeUI<UIColorEdit>(ctx, sel->TextGlowColor.a > 0.01f ? sel->TextGlowColor : UIColor{ 0.60f, 0.60f, 0.75f, 0.85f },
                [weakSel](const UIColor& c) { if (auto t = weakSel.Lock()) t->TextGlowColor = c; })));
            m_InspectorList->AddChild(fxSec);
        }

        // --- 5. Transform (Noesis Studio 2D Render Transform: Translate, Scale, Rotation, Skew, Origin!) ---
        if (matchProp("Transform Translate Scale Rotation Skew Origin"))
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

            xSec->AddContent(makeRow("Rotation", makeDrag(sel->RenderTransform.Rotation, 1.0f, -360.0f, 360.0f, "{:.1f} deg",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Rotation = v; })));

            auto skRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            skRow->WidthMode = UISizeMode::Fill;
            auto skx = makeDrag(sel->RenderTransform.Skew.x, 0.5f, -75.0f, 75.0f, "X {:.1f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Skew.x = v; });
            auto sky = makeDrag(sel->RenderTransform.Skew.y, 0.5f, -75.0f, 75.0f, "Y {:.1f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Skew.y = v; });
            skx->WidthMode = UISizeMode::Fill; sky->WidthMode = UISizeMode::Fill;
            skRow->AddChild(skx); skRow->AddChild(sky);
            xSec->AddContent(makeRow("Skew", skRow));

            auto ogRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            ogRow->WidthMode = UISizeMode::Fill;
            auto ogx = makeDrag(sel->RenderTransform.Pivot.x, 0.02f, 0.0f, 1.0f, "X {:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Pivot.x = v; });
            auto ogy = makeDrag(sel->RenderTransform.Pivot.y, 0.02f, 0.0f, 1.0f, "Y {:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) t->RenderTransform.Pivot.y = v; });
            ogx->WidthMode = UISizeMode::Fill; ogy->WidthMode = UISizeMode::Fill;
            ogRow->AddChild(ogx); ogRow->AddChild(ogy);
            xSec->AddContent(makeRow("Origin", ogRow));

            m_InspectorList->AddChild(xSec);
        }

        // --- 5. Styling & Visual States (Noesis-style StyleClass, Variant, Modifiers, Hover States) ---
        if (matchProp("Classes Styling Variant Hover State"))
        {
            auto stySec = MakeUI<UICollapsingHeader>("Styling & States", true);

            auto clsIn = MakeUI<UITextInput>(sel->StyleClass, "e.g. Button, Panel, Card");
            clsIn->WidthMode = UISizeMode::Fill;
            clsIn->OnChanged = [this, weakSel](const std::string& v)
            {
                if (Ref<UIElement> t = weakSel.Lock()) { t->StyleClass = v; RefreshCodeView(); }
            };
            stySec->AddContent(makeRow("Style Key", clsIn));

            static const std::vector<std::string> kVariants = { "Default", "primary", "danger", "success", "warning" };
            int varIdx = 0;
            for (size_t i = 1; i < kVariants.size(); ++i)
                if (sel->StyleVariant == kVariants[i]) varIdx = static_cast<int>(i);
            auto varDrop = MakeUI<UIDropdown>(ctx, kVariants, varIdx, [this, weakSel](int idx)
            {
                if (Ref<UIElement> t = weakSel.Lock())
                {
                    PushUndoSnapshot();
                    t->StyleVariant = (idx > 0 && idx < static_cast<int>(kVariants.size())) ? kVariants[static_cast<size_t>(idx)] : std::string();
                    RefreshCodeView();
                }
            });
            varDrop->WidthMode = UISizeMode::Fill;
            stySec->AddContent(makeRow("Variant", varDrop));

            auto modGrid = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 4.0f, 4.0f);
            modGrid->AutoFlow = true;
            modGrid->WidthMode = UISizeMode::Fill;
            for (const char* cls : { "compact", "pill", "elevated", "glow" })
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
                        RefreshCodeView();
                    }
                });
                chip->StyleClasses.push_back("compact");
                chip->WidthMode = UISizeMode::Fill;
                chip->HeightMode = UISizeMode::Fixed;
                chip->FixedSize = { 0.0f, 26.0f };
                chip->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
                chip->InlineStyle.FontSize = 14.5f;
                chip->InlineStyle.BorderThickness = 1.0f;
                if (active)
                {
                    chip->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.22f };
                    chip->InlineStyle.BorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.80f };
                    chip->InlineStyle.TextToken = "$Text";
                }
                else
                {
                    chip->InlineStyle.FillToken = "$InputBg";
                    chip->InlineStyle.BorderToken = "$Border";
                    chip->InlineStyle.TextToken = "$TextMuted";
                }
                modGrid->AddChild(chip);
            }
            stySec->AddContent(makeRow("Modifiers", modGrid));

            // Interactive Hover State overrides (Noesis Visual States)
            const UIColor initHoverFill = sel->HoverFillColor.value_or(UIColor{ 0.216f, 0.216f, 0.231f, 1.0f });
            stySec->AddContent(makeRow("Hover Fill", MakeUI<UIColorEdit>(ctx, initHoverFill, [weakSel](const UIColor& c)
            {
                if (auto t = weakSel.Lock()) { t->Interactive = true; t->HoverFillColor = c; }
            })));

            const UIColor initHoverBrd = sel->HoverBorderColor.value_or(UIColor{ 0.216f, 0.580f, 1.0f, 1.0f });
            stySec->AddContent(makeRow("Hover Brd", MakeUI<UIColorEdit>(ctx, initHoverBrd, [weakSel](const UIColor& c)
            {
                if (auto t = weakSel.Lock()) { t->Interactive = true; t->HoverBorderColor = c; }
            })));

            stySec->AddContent(makeRow("Hover Scale", makeDrag(sel->HoverScale, 0.01f, 0.80f, 1.35f, "{:.2f}x",
                [weakSel](float v)
                {
                    if (auto t = weakSel.Lock())
                    {
                        if (std::abs(v - 1.0f) > 0.005f) t->Interactive = true;
                        t->HoverScale = v;
                    }
                })));

            m_InspectorList->AddChild(stySec);
        }
    }

    void UIEditorWorkspace::RebuildDataPanel()
    {
        // Sync active preset highlight
        for (size_t i = 0; i < m_DataSetBtns.size(); ++i)
        {
            const bool active = (static_cast<int>(i) == m_ActiveDataSet);
            auto& b = m_DataSetBtns[i];
            if (!b) continue;
            b->InlineStyle.BorderThickness = 1.0f;
            if (active)
            {
                b->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.22f };
                b->InlineStyle.BorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.80f };
                b->InlineStyle.TextToken = "$Text";
            }
            else
            {
                b->InlineStyle.FillToken = "$InputBg";
                b->InlineStyle.BorderToken = "$Border";
                b->InlineStyle.TextToken = "$TextMuted";
            }
        }

        if (!m_DataList) return;
        m_DataList->ClearChildren();

        std::vector<std::string> keys;
        keys.reserve(m_DataContext.GetValues().size());
        for (const auto& [k, _] : m_DataContext.GetValues()) keys.push_back(k);
        std::sort(keys.begin(), keys.end());

        if (keys.empty())
        {
            auto empty = MakeUI<UILabel>("No properties yet. Add a Key/Value above.", 14.5f);
            empty->InlineStyle.TextToken = "$TextMuted";
            m_DataList->AddChild(empty);
        }

        for (const std::string& k : keys)
        {
            auto card = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
            card->WidthMode = UISizeMode::Fill;
            card->DrawBackground = true;
            card->InlineStyle.FillToken = "$Surface1";
            card->InlineStyle.BorderToken = "$Border";
            card->InlineStyle.BorderThickness = 1.0f;
            card->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            card->Padding = UIThickness::Symmetric(8.0f, 5.0f);

            auto topRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
            topRow->WidthMode = UISizeMode::Fill;

            auto braceLbl = MakeUI<UILabel>("{}", 13.5f);
            braceLbl->FontName = "Bold";
            braceLbl->InlineStyle.TextToken = "$Accent";
            braceLbl->VAlign = UIAlignment::Center;
            topRow->AddChild(braceLbl);

            auto lbl = MakeUI<UILabel>(k, 15.0f);
            lbl->FontName = "SemiBold";
            lbl->VAlign = UIAlignment::Center;
            topRow->AddChild(lbl);

            topRow->AddChild(MakeUI<UISpacer>(1.0f));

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
            bindBtn->HeightMode = UISizeMode::Fixed;
            bindBtn->FixedSize = { 50.0f, 22.0f };
            bindBtn->InlineStyle.FillToken = "$InputBg";
            bindBtn->InlineStyle.BorderToken = "$Border";
            bindBtn->InlineStyle.BorderThickness = 1.0f;
            bindBtn->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
            bindBtn->InlineStyle.FontSize = 13.5f;
            bindBtn->InlineStyle.TextToken = "$TextMuted";
            bindBtn->Tooltip = "Bind selected element's property to {Binding " + k + "}";
            bindBtn->VAlign = UIAlignment::Center;
            topRow->AddChild(bindBtn);

            card->AddChild(topRow);

            auto valIn = MakeUI<UITextInput>(m_DataContext.Get(k), "value");
            valIn->WidthMode = UISizeMode::Fill;
            valIn->OnChanged = [this, key = k](const std::string& v)
            {
                m_DataContext.Set(key, v);
                ApplyDataContext();
            };
            card->AddChild(valIn);

            m_DataList->AddChild(card);
        }

        // Populate Collections (ItemsRepeater list sources) with Inline Collection Row Editor!
        if (m_DataCollectionsList)
        {
            m_DataCollectionsList->ClearChildren();
            const auto& allItems = m_DataContext.GetAllItems();
            if (allItems.empty())
            {
                auto noneLbl = MakeUI<UILabel>("No array collections (import .data.json or add ItemsRepeater).", 14.0f);
                noneLbl->WordWrap = true;
                noneLbl->InlineStyle.TextToken = "$TextMuted";
                m_DataCollectionsList->AddChild(noneLbl);
            }
            else
            {
                for (const auto& [name, rows] : allItems)
                {
                    auto colCard = MakeUI<UIStackBox>(UIOrientation::Vertical, 5.0f);
                    colCard->WidthMode = UISizeMode::Fill;
                    colCard->DrawBackground = true;
                    colCard->InlineStyle.FillToken = "$Surface1";
                    colCard->InlineStyle.BorderToken = "$Border";
                    colCard->InlineStyle.BorderThickness = 1.0f;
                    colCard->InlineStyle.CornerRadius = UICornerRadius::All(4.0f);
                    colCard->Padding = UIThickness::All(7.0f);

                    auto hdr = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
                    hdr->WidthMode = UISizeMode::Fill;
                    auto nLbl = MakeUI<UILabel>(name + " [" + std::to_string(rows.size()) + "]", 15.0f);
                    nLbl->FontName = "SemiBold";
                    nLbl->VAlign = UIAlignment::Center;
                    hdr->AddChild(nLbl);
                    hdr->AddChild(MakeUI<UISpacer>(1.0f));
                    auto addRowBtn = MakeUI<UIButton>("+ Row", [this, colName = name]()
                    {
                        std::vector<UIDataContext::DataRow> updated;
                        if (const auto* cur = m_DataContext.GetItems(colName)) updated = *cur;
                        UIDataContext::DataRow newRow;
                        if (!updated.empty())
                        {
                            for (const auto& [rk, rv] : updated.front())
                                newRow[rk] = (rk == "Index") ? std::to_string(updated.size()) : (rk + "_" + std::to_string(updated.size() + 1));
                        }
                        else
                            newRow["Value"] = "Item 1";
                        updated.push_back(std::move(newRow));
                        m_DataContext.SetItems(colName, std::move(updated));
                        ApplyDataContext();
                        RebuildDataPanel();
                        SetStatus("Added row to collection '" + colName + "'");
                    });
                    addRowBtn->StyleClasses.push_back("compact");
                    addRowBtn->HeightMode = UISizeMode::Fixed;
                    addRowBtn->FixedSize = { 58.0f, 24.0f };
                    addRowBtn->InlineStyle.FillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.18f };
                    addRowBtn->InlineStyle.BorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.72f };
                    addRowBtn->InlineStyle.BorderThickness = 1.0f;
                    addRowBtn->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
                    addRowBtn->InlineStyle.FontSize = 13.5f;
                    addRowBtn->InlineStyle.TextToken = "$Text";
                    hdr->AddChild(addRowBtn);
                    colCard->AddChild(hdr);

                    // Inline editable rows (up to first 8 rows)
                    const size_t showRows = std::min<size_t>(rows.size(), 8u);
                    for (size_t ri = 0; ri < showRows; ++ri)
                    {
                        auto rBox = MakeUI<UIStackBox>(UIOrientation::Vertical, 3.0f);
                        rBox->WidthMode = UISizeMode::Fill;
                        rBox->DrawBackground = true;
                        rBox->InlineStyle.FillToken = "$InputBg";
                        rBox->InlineStyle.BorderToken = "$Border";
                        rBox->InlineStyle.BorderThickness = 1.0f;
                        rBox->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
                        rBox->Padding = UIThickness::All(5.0f);

                        auto rTop = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
                        rTop->WidthMode = UISizeMode::Fill;
                        auto rIdxLbl = MakeUI<UILabel>("Row #" + std::to_string(ri + 1), 13.0f);
                        rIdxLbl->InlineStyle.TextToken = "$TextMuted";
                        rIdxLbl->VAlign = UIAlignment::Center;
                        rTop->AddChild(rIdxLbl);
                        rTop->AddChild(MakeUI<UISpacer>(1.0f));
                        auto rmBtn = MakeUI<UIButton>("-", [this, colName = name, ri]()
                        {
                            if (const auto* cur = m_DataContext.GetItems(colName); cur && ri < cur->size())
                            {
                                auto updated = *cur;
                                updated.erase(updated.begin() + static_cast<ptrdiff_t>(ri));
                                m_DataContext.SetItems(colName, std::move(updated));
                                ApplyDataContext();
                                RebuildDataPanel();
                            }
                        });
                        rmBtn->StyleClasses.push_back("compact");
                        rmBtn->WidthMode = UISizeMode::Fixed; rmBtn->HeightMode = UISizeMode::Fixed;
                        rmBtn->FixedSize = { 22.0f, 20.0f };
                        rmBtn->InlineStyle.FillToken = "$Surface1";
                        rmBtn->InlineStyle.BorderToken = "$Border";
                        rmBtn->InlineStyle.BorderThickness = 1.0f;
                        rmBtn->InlineStyle.CornerRadius = UICornerRadius::All(2.0f);
                        rmBtn->InlineStyle.TextToken = "$TextMuted";
                        rTop->AddChild(rmBtn);
                        rBox->AddChild(rTop);

                        std::vector<std::string> fkeys;
                        for (const auto& [fk, _] : rows[ri])
                            if (fk != "Index") fkeys.push_back(fk);
                        std::sort(fkeys.begin(), fkeys.end());
                        for (const std::string& fk : fkeys)
                        {
                            auto fRow = MakeUI<UIGrid>(
                                std::vector<UIGridLength>{ UIGridLength::Px(74.0f), UIGridLength::Star(1.0f) },
                                std::vector<UIGridLength>{}, 4.0f, 0.0f);
                            fRow->AutoFlow = true; fRow->WidthMode = UISizeMode::Fill;
                            auto fLbl = MakeUI<UILabel>(fk, 13.0f);
                            fLbl->InlineStyle.TextToken = "$TextMuted";
                            fLbl->VAlign = UIAlignment::Center;
                            auto fIn = MakeUI<UITextInput>(rows[ri].at(fk), fk);
                            fIn->WidthMode = UISizeMode::Fill;
                            fIn->OnChanged = [this, colName = name, ri, fk](const std::string& nv)
                            {
                                if (const auto* cur = m_DataContext.GetItems(colName); cur && ri < cur->size())
                                {
                                    auto updated = *cur;
                                    updated[ri][fk] = nv;
                                    m_DataContext.SetItems(colName, std::move(updated));
                                    ApplyDataContext();
                                }
                            };
                            fRow->AddChild(fLbl); fRow->AddChild(fIn);
                            rBox->AddChild(fRow);
                        }
                        colCard->AddChild(rBox);
                    }
                    m_DataCollectionsList->AddChild(colCard);
                }
            }
        }
    }

    void UIEditorWorkspace::RebuildResourcesPanel(bool forceRescanAssets)
    {
        m_ResourcesPopulated = true;
        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        const Ref<UIElement> sel = m_Selected.Lock();
        const std::string activeFont = sel ? sel->FontName : std::string();

        // 1. Font Assets: real rendered typography specimen cards!
        if (m_FontAssetsList)
        {
            m_FontAssetsList->ClearChildren();
            std::vector<std::string> fontNames;
            std::vector<std::string> registered = UIFont::GetRegisteredFontNames();
            if (registered.empty())
                registered = { "Regular", "SemiBold", "Bold", "Fantasy", "Pixel" };
            for (const char* preferred : { "Regular", "SemiBold", "Bold", "Fantasy", "Pixel" })
            {
                if (std::find(registered.begin(), registered.end(), preferred) != registered.end() &&
                    std::find(fontNames.begin(), fontNames.end(), preferred) == fontNames.end())
                    fontNames.push_back(preferred);
            }
            std::sort(registered.begin(), registered.end());
            for (const std::string& fn : registered)
                if (std::find(fontNames.begin(), fontNames.end(), fn) == fontNames.end())
                    fontNames.push_back(fn);

            for (const std::string& fn : fontNames)
            {
                const bool isActive = (!activeFont.empty() && activeFont == fn);
                auto card = MakeUI<UIStackBox>(UIOrientation::Vertical, 3.0f);
                card->WidthMode = UISizeMode::Fill;
                card->DrawBackground = true;
                card->Interactive = true;
                card->HitTestMode = UIHitTestMode::Self;
                card->Padding = UIThickness::Symmetric(10.0f, 7.0f);
                card->InlineStyle.FillToken = isActive ? "$Surface2" : "$Surface1";
                card->InlineStyle.BorderToken = isActive ? "$Accent" : "$Border";
                card->InlineStyle.BorderThickness = isActive ? 1.5f : 1.0f;
                card->InlineStyle.CornerRadius = UICornerRadius::All(4.0f);
                card->HoverFillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.14f };
                card->HoverBorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.85f };
                card->Tooltip = "Click to apply font '" + fn + "' to selected element";
                card->OnMouseDown = [](const UIPointerEvent& e) { return e.Button == UIMouseButton::Left; };
                card->OnMouseUp = [this, fn, weakCard = WeakRef<UIElement>(card)](const UIPointerEvent& e)
                {
                    if (e.Button != UIMouseButton::Left) return false;
                    if (Ref<UIElement> c = weakCard.Lock(); c && !c->GetBounds().Contains(e.Position)) return false;
                    if (Ref<UIElement> cur = m_Selected.Lock())
                    {
                        PushUndoSnapshot();
                        cur->FontName = fn;
                        RebuildInspector();
                        RebuildResourcesPanel();
                        RefreshCodeView();
                        SetStatus("Applied font '" + fn + "' to " + (cur->Name.empty() ? "element" : cur->Name));
                    }
                    else
                    {
                        SetStatus("Select an element first to apply font '" + fn + "'.");
                    }
                    return true;
                };

                auto topRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
                topRow->WidthMode = UISizeMode::Fill;
                topRow->HitTestMode = UIHitTestMode::PassThrough;

                auto glyphBox = MakeUI<UIOverlayBox>();
                glyphBox->WidthMode = UISizeMode::Fixed;
                glyphBox->HeightMode = UISizeMode::Fixed;
                glyphBox->FixedSize = { 38.0f, 32.0f };
                glyphBox->DrawBackground = true;
                glyphBox->InlineStyle.FillToken = "$InputBg";
                glyphBox->InlineStyle.BorderToken = "$Border";
                glyphBox->InlineStyle.BorderThickness = 1.0f;
                glyphBox->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
                glyphBox->HitTestMode = UIHitTestMode::PassThrough;
                auto aa = MakeUI<UILabel>("Aa", 20.0f);
                aa->FontName = fn;
                aa->HAlign = UIAlignment::Center;
                aa->VAlign = UIAlignment::Center;
                aa->InlineStyle.TextToken = "$Text";
                aa->HitTestMode = UIHitTestMode::None;
                glyphBox->AddChild(aa);
                topRow->AddChild(glyphBox);

                auto metaCol = MakeUI<UIStackBox>(UIOrientation::Vertical, 1.0f);
                metaCol->WidthMode = UISizeMode::Fill;
                metaCol->VAlign = UIAlignment::Center;
                metaCol->HitTestMode = UIHitTestMode::PassThrough;

                auto nameRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
                nameRow->WidthMode = UISizeMode::Fill;
                nameRow->HitTestMode = UIHitTestMode::PassThrough;
                auto titleLbl = MakeUI<UILabel>(fn, 15.5f);
                titleLbl->FontName = "SemiBold";
                titleLbl->InlineStyle.TextToken = "$Text";
                titleLbl->HitTestMode = UIHitTestMode::None;
                nameRow->AddChild(titleLbl);
                nameRow->AddChild(MakeUI<UISpacer>(1.0f));
                auto tagLbl = MakeUI<UILabel>(isActive ? "Active" : "Apply", 13.0f);
                tagLbl->InlineStyle.TextToken = isActive ? "$Accent" : "$TextMuted";
                tagLbl->VAlign = UIAlignment::Center;
                tagLbl->HitTestMode = UIHitTestMode::None;
                nameRow->AddChild(tagLbl);
                metaCol->AddChild(nameRow);

                auto sampleLbl = MakeUI<UILabel>("The quick brown fox 0123", 14.0f);
                sampleLbl->FontName = fn;
                sampleLbl->InlineStyle.TextToken = "$TextMuted";
                sampleLbl->HitTestMode = UIHitTestMode::None;
                metaCol->AddChild(sampleLbl);

                topRow->AddChild(metaCol);
                card->AddChild(topRow);
                m_FontAssetsList->AddChild(card);
            }
        }

        // 2. Live Image & SVG Assets Browser: scans project assets (EmbeddedMode) or assets/ (standalone)
        if (m_ImageAssetsGrid && (forceRescanAssets || m_ImageAssetsGrid->GetChildren().empty()))
        {
            if (forceRescanAssets)
                m_ImageAssetsGrid->ClearChildren();

            struct AssetEntry { std::string Path; std::string Display; std::string Ext; bool IsIcon; };
            std::vector<AssetEntry> discovered;
            std::error_code ec;

            std::filesystem::path scanRoot;
            if (m_Options.EmbeddedMode)
                scanRoot = m_ProjectAssetRoot;
            else
                scanRoot = !m_ProjectAssetRoot.empty() ? m_ProjectAssetRoot : std::filesystem::path("assets");

            constexpr size_t kMaxAssetTiles = 32;
            constexpr uintmax_t kMaxThumbBytes = 4u * 1024u * 1024u;
            if (!scanRoot.empty() && std::filesystem::exists(scanRoot, ec) && std::filesystem::is_directory(scanRoot, ec))
            {
                auto it = std::filesystem::recursive_directory_iterator(
                    scanRoot, std::filesystem::directory_options::skip_permission_denied, ec);
                for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
                {
                    const auto& de = *it;
                    if (de.is_directory(ec))
                    {
                        const std::string dirName = ToLowerStr(de.path().filename().string());
                        if (!dirName.empty() && (dirName[0] == '.' || dirName == "shadercache" || dirName == "cache" || dirName == "bin" || dirName == "obj"))
                            it.disable_recursion_pending();
                        continue;
                    }
                    if (!de.is_regular_file(ec)) continue;
                    std::string ext = ToLowerStr(de.path().extension().string());
                    if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".svg")
                        continue;
                    const uintmax_t fsize = de.file_size(ec);
                    if (!ec && fsize > kMaxThumbBytes)
                        continue;

                    std::string rel;
                    if (m_Options.EmbeddedMode)
                    {
                        std::filesystem::path relPath = std::filesystem::relative(de.path(), scanRoot, ec);
                        rel = ec ? de.path().generic_string() : relPath.generic_string();
                    }
                    else
                    {
                        rel = de.path().generic_string();
                    }
                    std::string stem = de.path().stem().string();
                    std::string extUp = ext.substr(1);
                    for (char& ch : extUp) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                    const bool isIcon = (ext == ".svg" || ext == ".png");
                    discovered.push_back({ rel, stem, extUp, isIcon });
                    if (discovered.size() >= kMaxAssetTiles)
                        break;
                }
                std::sort(discovered.begin(), discovered.end(), [](const AssetEntry& a, const AssetEntry& b) { return a.Path < b.Path; });
            }
            if (discovered.empty() && !m_Options.EmbeddedMode)
            {
                discovered = {
                    { "assets/templates/hytale_world.jpg",     "hytale_world",     "JPG", false },
                    { "assets/templates/minecraft_keyart.jpg", "minecraft_keyart", "JPG", false },
                    { "assets/templates/fantasy_backdrop.jpg", "fantasy_backdrop", "JPG", false },
                    { "assets/templates/ombras_1.jpg",         "ombras_paladin",   "JPG", false },
                    { "assets/templates/ombras_2.jpg",         "ombras_ranger",    "JPG", false },
                    { "assets/templates/ombras_3.jpg",         "ombras_necro",     "JPG", false },
                    { "assets/templates/ombras_4.jpg",         "ombras_oracle",    "JPG", false },
                    { "assets/templates/mc_grass.png",         "mc_grass",         "PNG", true  },
                    { "assets/templates/mc_steve.png",         "mc_steve",         "PNG", true  },
                    { "assets/templates/item_sword.png",       "item_sword",       "PNG", true  },
                    { "assets/templates/item_potion.png",      "item_potion",      "PNG", true  },
                    { "assets/templates/item_shield.png",      "item_shield",      "PNG", true  }
                };
            }
            if (discovered.empty())
            {
                auto emptyLbl = MakeUI<UILabel>("No PNG / JPG / SVG assets found in project.", 13.5f);
                emptyLbl->InlineStyle.TextToken = "$TextMuted";
                m_ImageAssetsGrid->AddChild(emptyLbl);
            }

            for (const auto& entry : discovered)
            {
                const std::string& ext = entry.Ext;
                auto tile = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
                tile->WidthMode = UISizeMode::Fill;
                tile->DrawBackground = true;
                tile->Interactive = true;
                tile->HitTestMode = UIHitTestMode::Self;
                tile->Padding = UIThickness::All(5.0f);
                tile->InlineStyle.FillToken = "$Surface1";
                tile->InlineStyle.BorderToken = "$Border";
                tile->InlineStyle.BorderThickness = 1.0f;
                tile->InlineStyle.CornerRadius = UICornerRadius::All(4.0f);
                tile->HoverFillColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.14f };
                tile->HoverBorderColor = UIColor{ 0.216f, 0.580f, 1.0f, 0.85f };
                tile->Tooltip = entry.Path + "  (click to apply to selected Image or insert)";
                tile->OnMouseDown = [](const UIPointerEvent& e) { return e.Button == UIMouseButton::Left; };
                tile->OnMouseUp = [this, src = entry.Path, isIcon = entry.IsIcon, weakTile = WeakRef<UIElement>(tile)](const UIPointerEvent& e)
                {
                    if (e.Button != UIMouseButton::Left) return false;
                    if (Ref<UIElement> t = weakTile.Lock(); t && !t->GetBounds().Contains(e.Position)) return false;
                    if (Ref<UIElement> selEl = m_Selected.Lock())
                    {
                        if (auto* existingImg = dynamic_cast<UIImage*>(selEl.get()))
                        {
                            PushUndoSnapshot();
                            existingImg->SetSource(src);
                            RebuildInspector();
                            RefreshCodeView();
                            SetStatus("Applied image '" + src + "'");
                            return true;
                        }
                    }
                    PushUndoSnapshot();
                    auto img = CreateRef<UIImage>();
                    img->SetSource(src);
                    img->Stretch = isIcon ? UIImageStretch::Uniform : UIImageStretch::UniformToFill;
                    img->WidthMode = UISizeMode::Fixed;
                    img->HeightMode = UISizeMode::Fixed;
                    img->FixedSize = isIcon ? UIVec2{ 64.0f, 64.0f } : UIVec2{ 160.0f, 100.0f };
                    UIElement* target = m_DocRoot.get();
                    if (Ref<UIElement> selEl = m_Selected.Lock(); selEl && IsContainerTag(UIRegistry::Get().GetTagName(*selEl)))
                        target = selEl.get();
                    if (target)
                    {
                        target->AddChild(img);
                        SelectElement(img.get());
                        RebuildHierarchy();
                        RefreshCodeView();
                        SetStatus("Inserted Image '" + src + "'");
                    }
                    return true;
                };

                // Real bitmap / SVG thumbnail frame
                auto thumbFrame = MakeUI<UIOverlayBox>();
                thumbFrame->WidthMode = UISizeMode::Fill;
                thumbFrame->HeightMode = UISizeMode::Fixed;
                thumbFrame->FixedSize = { 0.0f, 64.0f };
                thumbFrame->DrawBackground = true;
                thumbFrame->ClipChildren = true;
                thumbFrame->InlineStyle.FillToken = "$InputBg";
                thumbFrame->InlineStyle.BorderToken = "$Border";
                thumbFrame->InlineStyle.BorderThickness = 1.0f;
                thumbFrame->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
                thumbFrame->HitTestMode = UIHitTestMode::None;

                auto thumb = CreateRef<UIImage>();
                thumb->SetSource(entry.Path);
                thumb->Stretch = entry.IsIcon ? UIImageStretch::Uniform : UIImageStretch::UniformToFill;
                thumb->WidthMode = UISizeMode::Fill;
                thumb->HeightMode = UISizeMode::Fill;
                thumb->Padding = entry.IsIcon ? UIThickness::All(8.0f) : UIThickness::All(0.0f);
                thumb->HitTestMode = UIHitTestMode::None;
                thumbFrame->AddChild(thumb);
                tile->AddChild(thumbFrame);

                auto capRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
                capRow->WidthMode = UISizeMode::Fill;
                capRow->HitTestMode = UIHitTestMode::None;
                auto nameLbl = MakeUI<UILabel>(entry.Display, 13.5f);
                nameLbl->InlineStyle.TextToken = "$Text";
                nameLbl->HitTestMode = UIHitTestMode::None;
                capRow->AddChild(nameLbl);
                capRow->AddChild(MakeUI<UISpacer>(1.0f));
                auto extLbl = MakeUI<UILabel>(ext, 12.0f);
                extLbl->InlineStyle.TextToken = "$TextMuted";
                extLbl->VAlign = UIAlignment::Center;
                extLbl->HitTestMode = UIHitTestMode::None;
                capRow->AddChild(extLbl);
                tile->AddChild(capRow);

                m_ImageAssetsGrid->AddChild(tile);
            }
        }

        // 2b. Brush & Style Presets (1-click apply to selected element!)
        if (m_PresetsList && m_PresetsList->GetChildren().empty())
        {
            struct StylePreset { const char* Name; UIColor Top; UIColor Bot; UIColor Brd; float Rad; bool Radial; float Glow; };
            static constexpr StylePreset kPresets[] = {
                { "Ombra Velvet",  { 0.200f, 0.200f, 0.251f, 0.94f }, { 0.080f, 0.075f, 0.120f, 0.98f }, { 0.529f, 0.529f, 0.659f, 0.90f }, 2.0f, false, 12.0f },
                { "Frosted Glass", { 0.145f, 0.175f, 0.235f, 0.72f }, { 0.090f, 0.110f, 0.155f, 0.84f }, { 0.420f, 0.540f, 0.720f, 0.55f }, 8.0f, false, 0.0f  },
                { "Radial Halo",   { 0.340f, 0.520f, 0.980f, 0.65f }, { 0.050f, 0.080f, 0.180f, 0.00f }, { 0.340f, 0.520f, 0.980f, 0.40f }, 12.0f, true, 0.0f  },
                { "Crimson Alert", { 0.720f, 0.160f, 0.220f, 0.95f }, { 0.380f, 0.080f, 0.120f, 0.95f }, { 0.980f, 0.360f, 0.420f, 0.85f }, 4.0f, false, 8.0f  }
            };
            auto pGrid = MakeUI<UIGridBox>(2, 5.0f, 5.0f);
            pGrid->MinColumnWidth = 96.0f;
            pGrid->WidthMode = UISizeMode::Fill;
            for (const auto& pr : kPresets)
            {
                auto btn = MakeUI<UIButton>(pr.Name, [this, pr]()
                {
                    if (Ref<UIElement> t = m_Selected.Lock())
                    {
                        PushUndoSnapshot();
                        t->DrawBackground = true;
                        t->InlineStyle.FillToken.clear();
                        t->InlineStyle.FillColor = pr.Top;
                        t->InlineStyle.FillColorBottom = pr.Bot;
                        t->InlineStyle.UseGradient = true;
                        t->UseRadialGradient = pr.Radial;
                        t->InlineStyle.BorderColor = pr.Brd;
                        t->InlineStyle.BorderThickness = 1.5f;
                        t->InlineStyle.CornerRadius = UICornerRadius::All(pr.Rad);
                        if (pr.Glow > 0.0f) { t->TextGlowBlur = pr.Glow; t->TextGlowColor = pr.Brd; }
                        RebuildInspector();
                        RefreshCodeView();
                        SetStatus(std::string("Applied preset '") + pr.Name + "'");
                    }
                });
                btn->StyleClasses.push_back("compact");
                btn->WidthMode = UISizeMode::Fill;
                btn->HeightMode = UISizeMode::Fixed;
                btn->FixedSize = { 0.0f, 30.0f };
                btn->InlineStyle.FillColor = pr.Top;
                btn->InlineStyle.FillColorBottom = pr.Bot;
                btn->InlineStyle.UseGradient = true;
                btn->UseRadialGradient = pr.Radial;
                btn->InlineStyle.BorderColor = pr.Brd;
                btn->InlineStyle.BorderThickness = 1.0f;
                btn->InlineStyle.CornerRadius = UICornerRadius::All(3.0f);
                btn->InlineStyle.FontSize = 13.5f;
                btn->InlineStyle.TextColor = UIColor{ 0.95f, 0.96f, 0.99f, 1.0f };
                pGrid->AddChild(btn);
            }
            m_PresetsList->AddChild(pGrid);
        }

        // 3. Theme Color Resources ($Tokens)
        if (!m_ThemeList || (!forceRescanAssets && !m_ThemeList->GetChildren().empty())) return;
        m_ThemeList->ClearChildren();
        if (!ctx || !ctx->GetTheme()) return;

        const Ref<UITheme> theme = ctx->GetTheme();
        for (const char* tok : { "Background", "Surface0", "Surface1", "Surface2", "Border", "Accent", "Success", "Warning", "Danger", "Text", "TextMuted" })
        {
            auto row = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(96.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 6.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(tok, 15.0f);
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
        else if (auto* rep = dynamic_cast<UIItemsRepeater*>(created.get()))
        {
            // A working sample: rows from the Data panel's "Items" list, each a button sending Command="SelectItem".
            rep->ItemsSource = "Items";
            rep->ItemTemplateXml = "<Button Text=\"{Binding Value}\" Command=\"SelectItem\" CommandParameter=\"{Binding Value}\" />";
            if (!m_DataContext.GetItems("Items"))
                m_DataContext.SetItems("Items", { { { "Value", "Sword" } }, { { "Value", "Shield" } }, { { "Value", "Potion" } } });
        }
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
        if (dynamic_cast<UIItemsRepeater*>(created.get()))
        {
            ApplyDataContext();
            RebuildDataPanel();
        }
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

    bool UIEditorWorkspace::HasActiveAnimatedWidgets(const UIElement* el)
    {
        if (!el || !el->Visible)
            return false;
        if (const auto* lot = dynamic_cast<const UILottie*>(el))
            if (lot->Playing && lot->IsLoaded()) return true;
        if (const auto* vid = dynamic_cast<const UIVideo*>(el))
            if (vid->Playing && (vid->IsDecoded() || vid->AmbientSmokeFallback)) return true;
        if (el->NoiseAmount > 0.0f && el->NoiseSeed < 0.0f)
            return true;
        for (const auto& child : el->GetChildren())
            if (HasActiveAnimatedWidgets(child.get()))
                return true;
        return false;
    }

    void UIEditorWorkspace::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(static_cast<uint8_t>(m_ViewMode), m_FullscreenPreview, m_LightTheme, m_ArtboardSize.x, m_ArtboardSize.y,
          m_StageZoom, m_Storyboard.Playing, m_Storyboard.CurrentTime, m_LaunchAnimActive, m_LaunchProgress,
          m_OmbrasMoodAnimating, m_VitalsAnimating, m_HeroFadeAnimating, m_HeroFadeT, m_PreviewToastTimer);
    }
}

#pragma once

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "NoxUI/Core/UIInteractivity.h"
#include "NoxUI/Core/UIRef.h"
#include "NoxUI/Core/UIStateHash.h"
#include "NoxUI/Core/UITheme.h"
#include "NoxUI/Core/UITypes.h"

namespace NoxUI
{
    class UIContext;
    class UIDrawList;
    struct UIPaintMemo;

    class UIElement : public RefCounted
    {
    public:
        UIElement();
        ~UIElement() override;

        uint64_t GetId() const { return m_Id; }

        // Tree management
        void AddChild(const Ref<UIElement>& child);
        void RemoveChild(const Ref<UIElement>& child);
        void ClearChildren();

        UIElement* GetParent() const { return m_Parent; }
        const std::vector<Ref<UIElement>>& GetChildren() const { return m_Children; }
        // A visible child is under `pos`. A popup's backdrop asks this before it dismisses: a press on the popup's own rows
        // bubbles up to the backdrop too, and must not close it before the row sees the release.
        bool AnyChildContains(const UIVec2& pos) const
        {
            for (const auto& child : m_Children)
            {
                if (child && child->Visible && child->GetBounds().Contains(pos))
                    return true;
            }
            return false;
        }

        // Layout pass (Pass 1: bottom-up Measure, Pass 2: top-down Arrange)
        UIVec2 Measure();
        // The height this element needs at `width` (text wraps, a grid adds rows): override ComputeHeightForWidth, call HeightForWidth.
        // HeightForWidth remembers its answers during a layout pass (UIContext marks it): containers ask each child several times
        // (measuring a slot, then arranging it, then the child asks its own children), which nested stacks multiplied per level.
        // With the layout cache (UIContext::SetLayoutCache) it keeps them across frames while nothing inside the element changed.
        // Returns the element's own height (excluding Margin) at `width`.
        virtual float ComputeHeightForWidth(float /*width*/) { return std::max(0.0f, m_DesiredSize.y - Margin.Vertical()); }
        float HeightForWidth(float width);
        void Arrange(const UIRect& allottedRect);
        // UIContext: the layout pass begins (HeightForWidth remembers answers until it ends) and ends.
        static void BeginLayoutPass() { s_LayoutPass = ++s_LayoutPassCounter; }
        static void EndLayoutPass() { s_LayoutPass = 0; }
        // Clears cached measure/arrange/paint results (call when mutating layout fields inside ArrangeChildren).
        void InvalidateCaches();

        const UIRect& GetBounds() const { return m_Bounds; }
        const UIVec2& GetDesiredSize() const { return m_DesiredSize; }
        // The size limits this element lays out with: MinSize / MaxSize narrowed by its style's min_width, max_width, width, height.
        UIVec2 LayoutMinSize() const;
        UIVec2 LayoutMaxSize() const;
        // The least width (Margin excluded) this element shows its content in; narrower, something is lost (a number field's
        // digits). The default is LayoutMinSize().x: most editors shrink without losing anything (a text field scrolls, a drop-down
        // elides its text, a segmented control narrows its segments). A stack's is its children's (side by side: their sum and
        // the gaps). UIPropertyRow puts its label above an editor whose minimum width does not fit beside it (stack_cramped).
        // Call after Measure.
        virtual float MinimumWidth() { return LayoutMinSize().x; }
        // This frame's resolved style (the theme's class, variant and state, blended while a transition runs).
        const UIStyleBox& GetStyle() const { return m_CurrentStyle; }

        // Style & Paint
        void UpdateStylesRecursive(const UITheme& theme, float dt);
        void PaintRecursive(UIDrawList& drawList, const UITheme& theme);
        // The opacity this element is drawn with: Opacity, times the theme's disabled_opacity when VeilWhenDisabled fades it.
        float PaintOpacity(const UITheme& theme) const;

        // Fingerprint (UIStateHash.h): HashState adds everything this element's own layout and paint read -- its fields, its
        // interaction state (hover, drag, caret, scroll), its animation state, values read through callbacks -- and not its children
        // (the context keys each element after the style pass with it, and combines the keys of the ones inside). A class that
        // overrides it also overrides StateHashClass to return its own typeid: an element whose class does not (a subclass with fields
        // of its own) is never skipped, reused or copied, and keeps the frames it is in drawn in full.
        virtual void HashState(UIStateHasher& h) const;
        virtual const std::type_info& StateHashClass() const { return typeid(UIElement); }
        // This element and, when visible, everything inside it, in one hasher (tests and tools; the context keys elements one by one).
        void HashTree(UIStateHasher& h) const;
        // For the layout and paint caches (UIContext::SetLayoutCache / SetPaintCache), which key each element on its own: state
        // this element's layout or paint reads from outside itself and the elements inside it -- an owner it paints from (a dock
        // space's splitters), a model a callback reads. The parent's own state and bounds are always part of the key, and so is
        // the pointer (position, buttons, modifiers) for the element under it, the captured one and the focused one.
        virtual void HashPaintDependencies(UIStateHasher& /*h*/) const {}

        // Effective paint/input transform (override in scaling containers like UIScaleBox).
        virtual UIRenderTransform GetEffectiveTransform() const { return RenderTransform; }
        UIVec2 ParentToLocal(const UIVec2& parentPos) const;
        UIVec2 LocalToParent(const UIVec2& localPos) const;
        UIVec2 ScreenToLocal(const UIVec2& screenPos) const;
        UIVec2 LocalToScreen(const UIVec2& localPos) const;
        UIVec2 ScreenDeltaToLocal(const UIVec2& screenDelta) const;

        // Hit-testing (reverse paint order, RenderTransform-aware)
        virtual UIElement* HitTest(const UIVec2& pos);
        virtual UICursorShape GetCursorShape(const UIVec2& /*pos*/) const
        {
            return (Interactive || OnMouseDown || OnMouseUp) ? UICursorShape::Hand : UICursorShape::Default;
        }

        // State helpers (managed by UIContext)
        UIState GetState() const { return m_State; }
        void SetStateFlag(UIState flag, bool enabled);
        bool IsEnabled() const { return !HasState(m_State, UIState::Disabled); }
        void SetEnabled(bool enabled) { SetStateFlag(UIState::Disabled, !enabled); }

        // Public layout / visual properties
        std::string Name;
        std::string StyleClass = "Panel";
        std::string StyleVariant;
        // The variant the controls inside take when they have none of their own (a card's fields and buttons: "inset", concept F's
        // controls in a filled block -- fields a step darker, buttons and chips a step lighter; the theme says what each class does).
        std::string ChildStyleVariant;
        // StyleVariant, else the nearest ChildStyleVariant (or style `child_variant`) above this element, else empty.
        const std::string& EffectiveStyleVariant() const;
        // The variant the ancestors pass down (ChildStyleVariant / a style's child_variant), whatever this element's own is: an
        // element with its own variant still takes its sizes from it (UITheme::ApplyContextLayout).
        const std::string& ContextStyleVariant() const;
        std::vector<std::string> StyleClasses; // extra CSS/utility classes applied in order (.cls, StyleClass.cls)
        UIStylePatch InlineStyle;              // per-element inline style overrides (applied after theme cascade)
        std::string FontName;                  // named font asset or .ttf path (e.g. "Bold", "SemiBold", "Fantasy", "Pixel")
        // The font this element's text uses: its own FontName, else its style's `font` (.nstyle), else empty (the default font).
        const std::string& GetFontName() const { return !FontName.empty() ? FontName : m_CurrentStyle.Font; }
        std::vector<std::pair<std::string, std::string>> PropertyBindings; // XML {Binding Key} pairs: (PropertyName, DataKey)
        std::vector<UIVisualStateGroup> VisualStateGroups;                 // Noesis Studio Visual States (Normal/MouseOver/Pressed/Selected/custom)
        std::vector<UITrigger> Triggers;                                   // Declarative Event & Data Triggers
        std::string Command;                   // declarative MVVM command name (e.g. Command="StartGame")
        std::string CommandParameter;          // optional parameter passed to command (supports {Binding ...})
        // Optional interactive state overrides (work cleanly alongside InlineStyle custom colors!)
        std::optional<UIColor> HoverFillColor;
        std::optional<UIColor> HoverBorderColor;
        std::optional<UIColor> PressFillColor;
        float HoverScale = 1.0f;
        bool Interactive = false;
        std::string Tooltip;

        bool Visible = true;
        UIVisibility Visibility = UIVisibility::Visible;
        float Opacity = 1.0f;
        UIRenderTransform RenderTransform{};
        UIBlendMode BlendMode = UIBlendMode::Normal;
        float BlurRadius = 0.0f;
        float VignetteStrength = 0.0f;
        float VignetteSize = 0.25f;
        UIColor VignetteColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        float NoiseAmount = 0.0f;
        bool NoiseMonochromatic = true;
        float NoiseSeed = 0.0f;
        float GradientAngle = 0.0f; // degrees (0 = top-to-bottom, 90 = left-to-right)
        bool UseRadialGradient = false;
        std::string FillImage;      // ImageBrush texture path (draws over background fill)
        std::string HoverFillImage; // shown instead while hovered / pressed (empty: FillImage)
        std::string PressFillImage;
        glm::vec4 FillImageRegion{ 0.0f }; // x, y, width, height in texels: a part of the picture (an atlas); width 0: all of it
        UIThickness FillImageSlice;        // nine-slice: corners of this many texels keep their size
        bool FillImageNearest = false;     // hard texels (pixel art)
        UIColor TextGlowColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        float TextGlowBlur = 0.0f;
        bool Locked = false;        // Studio editor lock (skips canvas click selection)
        bool ClipChildren = false;
        bool DrawBackground = false;
        bool Focusable = false;
        // Tab goes to this element while it has the focus (a console line completes with it) instead of moving the focus on.
        bool CapturesTab = false;
        UIHitTestMode HitTestMode = UIHitTestMode::PassThrough;

        bool IsCollapsed() const { return !Visible || Visibility == UIVisibility::Collapsed; }
        bool IsPaintVisible() const { return Visible && Visibility == UIVisibility::Visible; }

        UISizeMode WidthMode = UISizeMode::Auto;
        UISizeMode HeightMode = UISizeMode::Auto;
        UIVec2 FixedSize{ 0.0f, 0.0f };
        UIVec2 MinSize{ 0.0f, 0.0f };
        UIVec2 MaxSize{ 1e6f, 1e6f };
        float FlexWeight = 1.0f;
        // Disabled with children: drawn faded as a whole (theme setting disabled_opacity, default 0.45), for containers whose
        // children draw themselves as enabled (a settings row and its checkbox). (The name is older: it once drew a veil over them.)
        bool VeilWhenDisabled = false;

        UIAlignment HAlign = UIAlignment::Stretch;
        UIAlignment VAlign = UIAlignment::Stretch;
        UIThickness Margin{};
        UIThickness Padding{}; // overrides or adds inner spacing
        // Padding comes from the style (`padding` in the theme) instead of the code: a settings card, a page's margins, a note.
        bool PaddingFromStyle = false;

        // Godot-style anchors (used by UIAnchorBox / UICanvas)
        UIVec2 AnchorMin{ 0.0f, 0.0f };
        UIVec2 AnchorMax{ 0.0f, 0.0f };
        UIThickness AnchorOffsets{};

        // Attached layout properties (used by UIGrid & UIDockPanel)
        uint32_t GridRow = 0;
        uint32_t GridColumn = 0;
        uint32_t GridRowSpan = 1;
        uint32_t GridColumnSpan = 1;
        UIDock Dock = UIDock::Left;

        // Applies a Godot-style anchor preset (sets AnchorMin/AnchorMax and optional pixel offsets).
        void SetAnchorPreset(UIAnchorPreset preset, const UIThickness& offsets = {});

        // Events (return true if handled to stop bubbling)
        virtual bool OnPointerEnter(const UIPointerEvent&);
        virtual bool OnPointerLeave(const UIPointerEvent&);
        virtual bool OnPointerDown(const UIPointerEvent& e);
        virtual bool OnPointerUp(const UIPointerEvent& e);
        virtual bool OnPointerMove(const UIPointerEvent&) { return false; }
        virtual bool OnMouseWheel(const UIPointerEvent&) { return false; }
        virtual bool OnKeyDown(const UIKeyEvent& e) { return OnKey ? OnKey(e) : false; }
        virtual bool OnTextInput(std::string_view) { return false; }
        // Fires matching declarative Triggers on this element.
        void FireTriggers(UITriggerEvent ev);
        // The keyboard focus came to the element or left it (a field applies what was typed when it leaves).
        virtual void OnFocusChanged(bool /*focused*/) {}

        std::function<bool(const UIPointerEvent&)> OnMouseDown;
        std::function<bool(const UIPointerEvent&)> OnMouseUp;
        // A key pressed while the element or one inside it has the keyboard (an element that overrides OnKeyDown decides itself):
        // a window's own shortcuts (Ctrl+S, Ctrl+Z) without a subclass.
        std::function<bool(const UIKeyEvent&)> OnKey;
        // Run once a frame by the context while the element is in its tree -- hidden ones too, so a sync can show its element again --
        // before layout: an element following a value (a field showing a setting changed elsewhere, a button enabled while something
        // holds). No list of updates to keep and no stale ones after the element is gone. It must not add or remove elements (use
        // UIContext::Defer for that).
        std::function<void()> OnSync;
        // OnSync of this element and everything inside it (the context calls it on its root and overlay each frame).
        void SyncRecursive();
        // Drops every OnSync in this element and below (what they read is going away before the elements do: an editor closed
        // while its window still shows for a frame).
        void ClearSyncsRecursive();

        // Drag & drop callbacks
        std::function<std::optional<UIDragPayload>()> OnDragStart;
        std::string AcceptedDropType;
        std::function<bool(const UIDragPayload&)> OnDrop;
        // Optional: whether this element takes the payload being dragged (checked before OnDrop and for the drop highlight, so a
        // target only lights up for what it accepts -- an asset field for its asset types). Unset: AcceptedDropType decides.
        std::function<bool(const UIDragPayload&)> CanDrop;

    protected:
        // Values the element reads from outside the UI every frame (a level meter's Source, a property grid's model): run with the
        // OnSync hooks (after this element's own), before the frame is fingerprinted -- so an idle frame cannot miss a change there.
        virtual void OnPoll() {}
        virtual void OnUpdate(float dt) {}
        virtual UIVec2 ComputeDesiredSize();
        virtual void ArrangeChildren(const UIRect& contentRect);
        // The style was resolved for this frame (before layout): a class takes what its style sets that it keeps in fields of its own
        // (a stack's gap, a property row's label column). Only what the style sets: what code set stays otherwise.
        virtual void ApplyStyleLayout(const UIStyleBox& /*style*/) {}
        // While arranging its children: they take the whole width it gives them, their max width (MaxSize, the style's max_width /
        // width) aside -- a horizontal stack laid out one under the other with stacked_full_width (UIStackBox::StackedFullWidth).
        virtual bool ChildrenSpanFullWidth() const { return false; }

        virtual void OnPaint(UIDrawList& drawList, const UITheme& theme);
        // Painted after the children and outside their clip rect: what must stay on top of the content (a scroll bar).
        virtual void OnPaintOverlay(UIDrawList& /*drawList*/, const UITheme& /*theme*/) {}
        // The rect children are clipped to when ClipChildren is set (the bounds; a scroll view leaves out its scroll bar's lane).
        virtual UIRect GetChildClipRect() const { return m_Bounds; }
        // The clip's corner radii: the style's when the element draws its background, else square (no visible corners to follow).
        glm::vec4 ChildClipRadii() const;

        const UIStyleBox& GetResolvedStyle() const { return m_CurrentStyle; }
        // For HashState of a widget that paints what callbacks give (curve samples, an icon painter, values read live): paints the
        // element (OnPaint, at its last bounds, with the current context's theme) into a scratch list and hashes the primitives --
        // exactly what it would draw now, whatever the callbacks read. Its measure must not depend on them.
        void HashPaintOutput(UIStateHasher& h, UIPaintMemo& memo) const;

    private:
        friend class UIContext;

        // ---- Layout and paint caches (UIContext::SetLayoutCache / SetPaintCache) ----
        // Every element is keyed on its own: its own fingerprint (HashState, HashPaintDependencies) and the keys of what is inside it.
        // Layout: the style pass keys each visible element after its children (UpdateStylesRecursive) -- the state layout reads.
        // Measure and Arrange then reuse what they found last time while the key, the bounds inside, the rect and the parent's own
        // state are what they were. Paint: keyed again after layout and hover (KeyPaintTree), with the bounds; an element whose key and
        // clip are last frame's is copied from last frame's list (PaintCached), the elements inside it with it.
        struct PaintPass
        {
            UIDrawList* Out = nullptr;
            const UIDrawList* Old = nullptr; // (last frame's list; its records carry Generation)
            const UITheme* Theme = nullptr;
            uint64_t Generation = 0;
            bool Replay = true;
            uint32_t Painted = 0, Replayed = 0;
            // The ranges copied from the old list, in the order they were appended (UIContext's dirty rects).
            struct Segment { uint32_t NewFirst, OldFirst, Count; };
            std::vector<Segment>* Segments = nullptr;
        };
        struct KeyContext
        {
            const UIElement* Hovered = nullptr;
            const UIElement* Captured = nullptr;
            const UIElement* Focused = nullptr;
            uint64_t PointerHash = 0;
        };
        static constexpr uint32_t kParentOuterClip = 0xFFFFFFFFu;
        // The fingerprint of this element's own state with the frame's epoch (theme, fonts, glyph atlas, viewport); false: its class
        // does not fingerprint everything it has.
        bool HashOwnKey(UIStateHasher& h) const;
        // The keys of this element and the visible ones inside (UIContext, after the style pass).
        void KeyTree();
        // Verify mode: every visible element's own state is still what the style pass keyed (an idle frame changed nothing).
        bool OwnKeysHold() const;
        UIStyleBox ResolveTarget(const UITheme& theme);
        // This element's own state is still what the style pass keyed (a parent may change a child's properties while it lays it out).
        bool OwnLayoutKeyHolds();
        // The key Measure and HeightForWidth reuse their answers under (0: nothing to reuse this pass).
        uint64_t MeasureKey();
        // The parent's own state and bounds for the layout keys (0: not keyed this pass, nothing to reuse).
        uint64_t ParentLayoutKey() const;
        // The veil of a disabled container and OnPaintOverlay: what PaintRecursive paints after the children.
        void PaintAfterChildren(UIDrawList& drawList, const UITheme& theme);
        void UpdateLayoutHash();
        // This element and the ones above it measure and arrange again: one inside them was measured or arranged outside their own
        // measure (arrange) -- a popup sized from an event -- so the sizes and bounds they remember may not hold.
        void ForgetLayoutUpward();
        uint64_t KeyPaintTree(const UIElement* parent, const KeyContext& context);
        void PaintCached(PaintPass& pass, uint32_t parentPrim, uint32_t parentClip, uint32_t parentOuter, bool parentOldValid, uint32_t parentOldPrim,
                         uint32_t parentOldClip, uint32_t parentOldOuter);
        // Set by UIContext for its frame (one context lays out and paints at a time).
        inline static uint64_t s_CacheEpoch = 0;
        inline static uint64_t s_KeyPass = 0;
        inline static bool s_LayoutCache = false;
        inline static const std::type_info* s_FirstIncomplete = nullptr;
        inline static std::vector<std::pair<const void*, uint64_t>>* s_Trace = nullptr;
        // Counts UpdateAndRender calls (after the OnSync hooks): HashPaintOutput paints an element once a frame.
        inline static uint64_t s_FrameSerial = 0;
        // Counted for UIContext's statistics: the elements a frame measured and arranged (not reused).
        inline static uint32_t s_MeasuredCount = 0;
        inline static uint32_t s_ArrangedCount = 0;

        // Keys (style pass): own, and with the ones inside.
        uint64_t m_KeyPass = 0;
        uint64_t m_OwnKey = 0;
        uint64_t m_TreeKey = 0;
        bool m_OwnComplete = false;
        bool m_TreeKeyed = false;
        bool m_OwnKeyStale = false;
        // The style the current one settled on was resolved for these (UpdateStylesRecursive resolves only when one changes).
        const UITheme* m_ResolvedTheme = nullptr;
        uint64_t m_ResolvedThemeVersion = 0;
        UIState m_ResolvedState = UIState::Normal;
        std::string m_ResolvedClass, m_ResolvedVariant, m_ResolvedContextVariant;
        uint64_t m_ResolvedExtrasHash = 0;
        // The bounds of this element and the visible ones inside it after its last Arrange.
        uint64_t m_LayoutHash = 0;
        // Measure
        uint64_t m_MeasureKeyPass = 0;
        uint64_t m_MeasureKeyThisPass = 0;
        uint64_t m_MeasureKey = 0;
        bool m_MeasureValid = false;
        uint64_t m_MeasureSerial = 0; // (counts the measures that found a size: the sizes inside changed when it did)
        // Arrange
        UIRect m_ArrangeRect{};
        uint64_t m_ArrangeTreeKey = 0;
        uint64_t m_ArrangeMeasureSerial = 0;
        uint64_t m_ArrangeParentKey = 0;
        uint64_t m_ArrangeLayoutHash = 0;
        bool m_ArrangeValid = false;
        bool m_InMeasure = false;
        bool m_InArrange = false;
        // Paint keys (after layout) and what this element and the ones inside it added to last frame's list, relative to its parent's
        // first primitive and clip rect then.
        uint64_t m_PaintStateKey = 0; // (own state, bounds and clip: what the children's keys take of their parent)
        uint64_t m_PaintOwnKey = 0;
        uint64_t m_PaintTreeKey = 0;
        bool m_PaintKeyed = false;
        struct PaintRecord
        {
            uint64_t Key = 0;
            uint64_t Generation = 0;
            glm::vec4 OuterRect{ 0.0f }, OuterRadii{ 0.0f }; // (the clip it was painted under: clips it pushed were cut by it)
            uint32_t PrimOffset = 0, PrimCount = 0, ClipOffset = 0, ClipCount = 0;
            uint32_t OuterRel = 0; // (kParentOuterClip: the clip the parent paints under; else a clip the parent pushed, from its first)
            bool Keyed = false;
            bool Valid = false;
        } m_PaintRecord;

        uint64_t m_Id = 0;
        UIElement* m_Parent = nullptr;
        std::vector<Ref<UIElement>> m_Children;

        UIVec2 m_DesiredSize{ 0.0f, 0.0f };
        UIRect m_Bounds{};

        UIState m_State = UIState::Normal;
        UIStyleBox m_CurrentStyle{};
        bool m_HasResolvedStyle = false;
        // The current style is the theme's style for StyleClass / StyleVariant / the state, exactly (no transition left): the
        // fingerprint then needs only those (theme version, class, variant, state), not the box.
        bool m_StyleSettled = false;
        bool m_DeferredBorder = false;
        bool m_LoadedTriggersFired = false;
        float m_NoisePhase = 0.0f;
        std::string m_FillImageLoadedPath;
        UITextureID m_FillImageTexId = kInvalidTextureID;
        glm::vec2 m_FillImageSize{ 0.0f };

        // HeightForWidth's answers in the current layout pass (two widths: a row asks its label and value at theirs, a stack at its own)
        // -- with the layout cache, kept while MeasureKey stays (and the desired size they were found with).
        uint64_t m_HeightForWidthPass = 0;
        uint64_t m_HeightForWidthCacheKey = 0;
        float m_HeightForWidthKey[2]{};
        float m_HeightForWidthValue[2]{};
        UIVec2 m_HeightForWidthDesired[2]{};
        uint8_t m_HeightForWidthCount = 0;
        uint8_t m_HeightForWidthNext = 0;
        inline static uint64_t s_LayoutPass = 0;
        inline static uint64_t s_LayoutPassCounter = 0;
    };

    // Adds `sync` to the element's OnSync, after what it runs already. The function lives in the element: capture the element by raw
    // pointer, never by Ref (a Ref to itself would keep it alive for ever).
    inline void AppendSync(UIElement& element, std::function<void()> sync)
    {
        if (!element.OnSync)
        {
            element.OnSync = std::move(sync);
            return;
        }
        element.OnSync = [first = std::move(element.OnSync), second = std::move(sync)]() { first(); second(); };
    }

    template <typename T, typename... Args>
    Ref<T> MakeUI(Args&&... args)
    {
        return Ref<T>(new T(std::forward<Args>(args)...));
    }
}

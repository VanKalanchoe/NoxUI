# NoxUI Modernization & Editor-Ready Architecture Plan

This document outlines the roadmap to evolve **NoxUI** from a fast retained-mode SDF widget toolkit into a modern, ergonomic, **NoesisGUI / Unity UI Toolkit / Unreal Slate-inspired** UI framework suitable for **game editors, desktop apps, in-game HUDs/menus, and in-world 3D UI** — with a clean foundation for a visual **NoxUI Editor**.

---

## 1. Design Principles

1. **One UI Framework for Everything**: Works identically for desktop tools, engine editors (`NoxEditor`), shipping game HUDs/menus (mouse, keyboard, and gamepad), and offscreen diegetic 3D surfaces.
2. **Retained-Mode Speed by Default**: Every new feature (partial style cascade, animations, transforms, bindings, markup) must preserve **idle-frame skipping**, **incremental layout/paint caching**, and **dirty-rect partial redraws**.
3. **Zero Boilerplate for Common Tasks**: Easy positioning (`UIGrid`, `UIDockPanel`, `UICanvas` anchor presets, `UIOverlayBox`), easy styling (multi-class cascade + inline fluent overrides), and reactive data binding (`Observable<T>`).
4. **Editor-Ready from the Ground Up**: Every widget exposes lightweight property metadata (`UIPropertyDesc`) and factory registration (`UIRegistry`) so serialization, hot-reload, live inspection, and a visual WYSIWYG editor work automatically.
5. **Fast, Lean Serialization**: Move away from slow `yaml-cpp` for UI trees/styles toward fast, human-friendly formats (XML/CSS-like or JSON via `pugixml`/`yyjson`) behind a clean serializer interface that can later cook to a binary `.nuib` format for shipping builds.

---

## 2. Serialization Format Strategy (Replacing YAML)

| Format | Current (`yaml-cpp`) | Recommended Replacement | Why |
|---|---|---|---|
| **UI Layouts (`.nui`)** | None yet | **XML via `pugixml`** (XAML/UXML-like) | Natural for deeply nested UI trees (`<VStack Spacing="8"><Button Text="Play" Classes="Primary" /></VStack>`), ~30× faster than `yaml-cpp`, tiny header/source footprint, easy to diff in Git. |
| **Themes / Styles (`.nstyle`)** | YAML via `yaml-cpp` | **CSS-like `.nstyle` parser** (custom, zero-dep) or **`yyjson`** | CSS-like syntax (`Button.Primary:hover { fill: $AccentHover; radius: 6; }`) is familiar to every developer/designer, parses in microseconds, and removes `yaml-cpp` from `NoxUI::Core`. |
| **Shipping Binary (`.nuib`)** | N/A | Flat binary serializer over `UIPropertyDesc` | Microsecond load times and near-zero heap allocations for shipped games. Built on the exact same `UIPropertyDesc` reflection layer; loader transparently loads `.nuib` if present, else `.nui`. |

---

## 3. Repository Structure & Visual UI Editor Placement

Keep the UI Editor **inside the `NoxUI` repo** (not a separate repo), split into a reusable library + thin standalone app:

```text
NoxUI/
├── include/NoxUI/          # Core library (zero SDL3 / GPU / Editor deps)
├── src/
├── tools/
│   ├── NoxUIEditorLib/     # Reusable Editor panels (Hierarchy, Canvas + Gizmos,
│   │                       # Property Inspector, Style Editor, Live Preview)
│   └── NoxUIEditor/        # Thin standalone SDL3 + NoxRHI host app
│                           # (gated by -DNOXUI_BUILD_EDITOR=OFF by default)
├── examples/UIDemo/
└── tests/
    ├── NoxUITests.cpp      # Fast unit tests
    └── UIFrameReplay.cpp   # Determinism, cache & dirty-rect verification
```

**Why this layout wins:**
- **Zero version skew**: New widgets/properties and their editor support ship in the same commit.
- **Zero bloat for consumers**: `noxiouse` links `NoxUI::Core` with `NOXUI_BUILD_EDITOR=OFF`.
- **Embeddable in `NoxEditor`**: Because the editor panels live in `NoxUI::EditorTools`, `NoxEditor` can dock the UI Editor directly as a native tab, while `NoxUIEditor.exe` runs standalone for rapid UI authoring.

---

## 4. Implementation Milestones

### Phase 1 — Core Hardening & Unit Tests *(Completed — commit `af7abaf`)*
- Fixed `Ref<T>` UAF + implicit downcast; added thread-safe `WeakRef<T>` and `RefCast<T>()`.
- Fixed `UIStateHasher` empty-slice UB, `Visible` toggle measure cache, double-counted margins in `UIStackBox`/`UIScrollView`, fixed-column `UIGridBox` wrapping, and `UIDockSpace` orphan cleanup.
- Fixed `UIContext` bubbling safety, `StopTextInput()`, multi-button capture, focusable ancestor lookup, `Ctrl+Tab` passthrough, and idle skipping for carets/toasts.
- Fixed `UIPrimitives.slang` embedded shader sync, `StageBits::Vertex` barriers, empty dirty-rect clear, `FrameGeometry` buffer retirement, and `UIMSDFData` signed-char kerning.
- Fixed `UITheme` atomic reload, transparent lookups, hex validation, variant clobbering, `UICommandList` scope/text checks, `NoxUI.h` umbrella header, and added `NoxUITests`.

---

### Milestone 2A — Modern Styling & NoesisGUI/WPF Positioning Foundation
- **Partial-Override Style System (`UIStyleRule`)**:
  - Replace all-or-nothing `UIStyleBox` rules with `std::optional<...>` per visual property so rules cleanly merge instead of clobbering.
  - Cascade order: `Base -> Class -> .Class1 .Class2 -> :hover/:focus/:pressed/:disabled -> Inline Element Overrides`.
  - Support multiple classes per element (`Classes({"Button", "Primary", "Compact"})`) and fluent inline overrides (`.Bg(...)`, `.Border(...)`, `.Radius(...)`, `.Pad(...)`, `.FontSize(...)`, `.TextColor(...)`).
- **Positioning & Layout Containers**:
  - **`UIVisibility`**: `Visible` | `Hidden` (reserves layout space, prevents layout jump) | `Collapsed` (0 space).
  - **`UIGrid`**: Explicit `RowDefs` / `ColDefs` (`Auto`, `Px(n)`, `Star(weight)`) + child attached layout properties (`GridRow`, `GridCol`, `RowSpan`, `ColSpan`).
  - **`UIDockPanel`**: Dock children to `Left` / `Top` / `Right` / `Bottom` with optional last-child fill.
  - **`UICanvas`**: Godot-style **Anchor Presets** (`TopLeft`, `TopRight`, `Center`, `BottomWide`, `FullRect`, etc.) + pixel offsets.
  - **`UIOverlayBox`**: Z-stacked container for HUD layers, notification badges, and loading masks.
  - **`Spacer()`** & upgraded `UIBuilder.h` fluent ergonomics.
- **Modern Design System**:
  - Refined `DefaultDark` + new `DefaultLight` themes with semantic tokens (`Surface0..3`, `TextPrimary/Secondary/Muted`, `Accent`, `Success/Warning/Danger`, spacing/radius scales) and crisp keyboard focus rings.
- **Unit Tests**: Cover partial style merging, multi-class precedence, `UIGrid` star/auto/span math, `UIDockPanel`, `UICanvas` anchor presets, and `UIVisibility::Hidden` vs `Collapsed`.

---

### Milestone 2B — Overlay Stack, Animations, UTF-8/Text Editing & HiDPI
- **Overlay Stack & Focus Scopes (Unreal CommonUI-inspired)**:
  - Replace single `m_Overlay` with `PushOverlay(element, options)` / `PopOverlay()` supporting backdrop dimming, click-outside dismissal, modal input blocking, focus trapping, and automatic focus restoration on pop.
  - Directional / Gamepad spatial focus navigation (`Up`/`Down`/`Left`/`Right` + `Confirm`/`Cancel`) for game UIs.
- **2D Render Transforms & Easing Animations**:
  - Per-element `RenderTransform` (`Translate`, `Scale`, `Pivot`, `Opacity`) applied at paint time without triggering layout.
  - Lightweight `UITween` / easing library (`EaseOutCubic`, `EaseOutBack`, `Spring`, etc.) that automatically settles so idle-frame skipping remains intact.
- **Full UTF-8 & Production Text Editing**:
  - UTF-8 codepoint decoding in `UIDrawList::AddText`, `UIFont` (dynamic Unicode range/fallback support beyond `0x0020..0x00FF`), `UITextInput`, and `UITextArea`.
  - `UITextInput`: Shift+Arrow & mouse-drag range selection, horizontal scrolling for long text, Ctrl+Left/Right word navigation, and Undo/Redo.
  - `UITextArea`: Selection, clipboard (Ctrl+A/C/X/V), theme integration, cached line index, and scroll-to-caret.
- **First-Class HiDPI (`dpiScale`)**:
  - Explicit logical-vs-physical coordinate contract in `UIContext` + `SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN` in `noxui_impl_sdl3.h` + crisp FreeType glyph rasterization at physical pixel size.
- **Rendering Scalability**:
  - Cull primitives against dirty rects in `RenderDrawDataRects` (`O(visible)` instead of `O(dirtyRects × totalPrimitives)`).
  - Fix sRGB/linear consistency for `TEXTURED_QUAD` tints and intra-primitive blending.
  - Improve `UIGlyphCache` packing (height-matched shelves / LRU or multi-page eviction).

---

### Milestone 2C — Property Reflection, Fast Markup (`.nui`/`.nstyle`) & Reactive Bindings
- **Lightweight Property Reflection & Widget Registry**:
  - `UIPropertyDesc` (name, type, category, default, getter/setter) + `UIRegistry` factory for all built-in widgets (and extensible for custom engine widgets).
- **Fast Declarative Markup (`.nui` XML via `pugixml`) + CSS-like `.nstyle` + Cooked Binary (`.nuib`)**:
  - Load/save full widget trees to `.nui` (XML) with live hot-reload in dev, plus a `.nuib` flat binary cooker/loader for shipping builds (`LoadUI("hud")` transparently loads `hud.nuib` if present, else `hud.nui`).
  - Remove `yaml-cpp` dependency from `NoxUI::Core` (migrate `UIDockSpace` layout persistence as well).
- **Reactive Data Binding (`Observable<T>` / `Bind`)**:
  - Simple `Observable<T>` / `UIPropertyBinding` helpers so game/editor ViewModels automatically push updates to widgets without manual `OnSync` lambdas.
- **Built-in Live UI Inspector / Widget Reflector**:
  - Toggleable debug overlay inside any `UIContext` (hover any widget to visualize bounds/margin/padding, inspect classes/styles, and edit `UIPropertyDesc` fields live).

---

### Milestone 3 — Visual NoxUI Editor (`tools/NoxUIEditorLib` + `tools/NoxUIEditor`)
- **Hierarchy Panel**: Tree view of the `.nui` widget tree with drag-and-drop reparenting, visibility toggles, and search.
- **WYSIWYG Canvas**: Drag-and-drop widget placement, anchor preset gizmos, margin/padding handles, responsive viewport presets (1080p, 1440p, 4K, Ultrawide, 16:10), and live Play/Interactive Preview toggle.
- **Property Inspector**: Auto-generated from `UIPropertyDesc` + inline style editor + class tag picker.
- **Theme / Token Editor**: Live `.nstyle` token & rule editing with instant preview across Dark/Light themes.
- **Embeddable**: Link `NoxUI::EditorTools` into `NoxEditor` as a dockable panel, or run `NoxUIEditor.exe` standalone.

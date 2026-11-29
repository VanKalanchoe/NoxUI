# NoxUI Studio — Modern Visual UI Editor Design Specification

## 1. Honest Diagnosis: Why the First Prototype Failed

The initial `NoxUIEditor` prototype failed to feel modern or usable for clear, fixable reasons:
1. **Built blind without visual inspection** — no screenshots were captured and reviewed during implementation.
2. **Wrong typography & density scale** — `DefaultDark.nstyle` uses `18px` font everywhere, causing cramped sidebars, clipped text (`Template: Settin...`), and oversized controls. Modern desktop tools (Figma, Noesis Studio, Blender, Rider) use **12–13px** UI text, **11px** muted section headers, and **24–26px** compact controls.
3. **Zero iconography** — every action (`Up`, `Dn`, `Dup`, `Del`, `Undo`, `Redo`, `Save`, `Design`, `Dark`) was rendered as a raw text button, creating a noisy wall of text.
4. **Wrong widgets for the job**:
   - Used a flat stack of `UIButton`s with `"[+] "` prefixes instead of NoxUI's real **`UITreeView`** (which already has chevrons, icons, eye visibility toggles, inline F2 rename, and drag-and-drop reparenting).
   - Crammed Palette + Hierarchy into one tiny vertical column instead of **tabbed drawers** (`Layers` | `Insert`) separated by resizable **`UISplitter`**s.
   - Used dropdowns and single sliders for layout properties instead of **visual Figma/Noesis widgets** (4-icon Alignment bars, 3×3 visual Anchor Preset picker, 2×2 `X/Y/W/H` geometry grid, 4-side `L/T/R/B` spacing, theme token color swatches).
5. **Incomplete Stage math** — zooming scaled the artboard visually without transforming pointer hit-testing/handles into artboard space, and there was no dot-grid backdrop or snap guides.

---

## 2. Visual Design System (Noesis Studio / Figma Grade)

### Surface Hierarchy (4-Tier Dark Studio Palette)
| Layer | Hex | Role |
|---|---|---|
| **Stage Backdrop** | `#0C0E13` | Deep canvas background with subtle `#1B202C` dot grid (20px spacing) |
| **Chrome / Sidebars** | `#13161E` | Left/Right panels, top bar, status bar |
| **Controls / Inputs** | `#1B1F2A` | Text fields, drag scalars, dropdowns, palette tiles |
| **Hover / Elevated** | `#242A38` | Hovered rows, active icon buttons, popups |
| **Hairline Border** | `#262C3A` | `1px` crisp panel dividers and input outlines |
| **Accent** | `#3B82F6` | Selection outline, active tabs, primary buttons, resize handles |
| **Snap Guide** | `#F43F5E` | Alignment & center snap lines while dragging |
| **Text Primary / Muted** | `#E6EAF2` / `#8490A5` | High-contrast labels vs subtle property names |

### Typography & Control Density
- **Top Bar**: `38px` tall, `1px` bottom hairline, icon buttons (`26×26`) with tooltips.
- **Section Headers**: `11px` muted uppercase (`LAYOUT`, `APPEARANCE`, `CONTENT`), `24px` tall, crisp chevron.
- **Inspector Rows**: `24px` control height, `80px` right-aligned muted label column + flexible control column, `6px` vertical rhythm.
- **Status Bar**: `22px` tall, muted `11.5px` telemetry (selection breadcrumb, cursor coords, zoom %, status message).

### Vector SDF Icon Library (`EditorIcons.h`)
All editor icons drawn via `UIDrawList` SDF primitives (zero PNG/font dependencies, infinitely sharp at any DPI):
- **Toolbar**: Select cursor, Hand pan, Undo, Redo, Save, Cook, Design/Preview play triangle, Sun/Moon theme toggle, Zoom reset.
- **Hierarchy & Palette**: Distinct icons for `VStack`, `HStack`, `Grid`, `DockPanel`, `Canvas`, `Overlay`, `ScrollView`, `Label`, `Button`, `TextInput`, `Slider`, `Toggle`, `CheckBox`, `ProgressBar`, `Badge`.
- **Inspector**: 4 Horizontal Align icons (`Start`, `Center`, `End`, `Stretch`), 4 Vertical Align icons, Link/Unlink padding lock, Eye visible/hidden.

---

## 3. Studio Workspace Layout

```text
┌──────────────────────────────────────────────────────────────────────────────┐
│ [NoxUI]  File ▾ │ Root › Header › ApplyBtn │ [Design|Code|Play] │ 800×520 ▾ 100% │ ↶ ↷ 💾 ☀ │
├──────────────────┬───────────────────────────────────────┬───────────────────┤
│ [Layers | Insert]│                                       │ [Design | Theme]  │
│ 🔍 Filter...     │     .  .  .  .  .  .  .  .  .  .      │                   │
│ ▾ [D] Settings   │     .  ┌───────────────────────┐  .   │ [Button] ApplyBtn │
│   ▾ [H] Header   │     .  │  Artboard (800×520)   │  .   │ ▾ LAYOUT          │
│     [T] Title  👁│     .  │   ┌───────────┐       │  .   │   W [72]  H [26]  │
│     [B] Apply  👁│     .  │   │  [Apply]  │◀──handles.   │   Align [◀|■|▶|↔] │
│   ▾ [G] Grid     │     .  │   └───────────┘       │  .   │   [3×3 Anchor]    │
│     [T] Volume 👁│     .  └───────────────────────┘  .   │   Pad [10] [5]    │
│     [S] Slider 👁│     .  .  .  .  .  .  .  .  .  .      │ ▾ APPEARANCE      │
│                  │                                       │   Fill [■] Tokens │
│                  │                                       │   Radius [4]      │
│                  │                                       │   Opacity ━━●━━   │
│                  │                                       │   Classes [pill]  │
├──────────────────┴───────────────────────────────────────┴───────────────────┤
│ Ready  •  1 selected (Button #ApplyBtn)                               100%   │
└──────────────────────────────────────────────────────────────────────────────┘
```

### Panel Details
1. **Resizable 3-Pane Split (`UISplitter`)**:
   - Left (`260px`, min `200px`, max `420px`) and Right (`300px`, min `260px`, max `460px`) panels resize smoothly with `UISplitter`.
2. **Left Panel (`Layers` | `Insert` Tabs)**:
   - **`Layers` tab**: Real `UITreeView` with expand/collapse, type icons, eye visibility toggle, F2 inline rename, drag-and-drop reparenting, and live search filter.
   - **`Insert` tab**: Clean 2-column icon+label tile grid grouped into `Layouts` and `Controls`. Supports **click-to-insert** AND **drag-and-drop directly onto the Stage**!
3. **Center Stage**:
   - **Dot-grid backdrop** + framed artboard with elevation shadow and zoom-aware inverse coordinate transform (picking & handles stay 100% pixel-accurate at any pan/zoom!).
   - **Smart Snap Guides**: While dragging/resizing on a `Canvas`, snaps to artboard center/edges and sibling edges with crisp magenta guide lines.
   - **`Design` | `Code` | `Play` mode switcher**:
     - `Design`: Interactive selection, 8-point resize handles, drag-to-move, snap guides.
     - `Code`: Live `.nui` XML editor/viewer synced with the document.
     - `Play`: Full live interactive preview of the UI with zero editor chrome over the artboard.
4. **Right Panel (`Design` | `Theme` Tabs)**:
   - **`Design` tab**:
     - **Visual Alignment Icon Bars** (4 icon buttons for HAlign, 4 for VAlign).
     - **Visual 3×3 Anchor Preset Grid** (interactive 3×3 dot/strip widget for `Canvas` children).
     - **Compact 2×2 Size & Position Grid** (`W`, `H` with `Auto`/`Fill`/`Px` pills, plus `X`/`Y` on `Canvas`).
     - **4-Side Margin & Padding** (`All` linked or `L / T / R / B` unlinked).
     - **Appearance** (`UIColorEdit` + clickable Theme Token swatch row `$Surface0`, `$Surface1`, `$Accent`, `$Danger`, `$Success`, `$Warning` + Border + Radius + Opacity + Class chips).
   - **`Theme` tab**: Live `.nstyle` token palette editor — click any token swatch to change the whole app's theme live.

---

## 4. Implementation & Visual Verification Workflow

1. **Iteration 1 — Studio Theme, Vector Icons & 3-Pane Shell**:
   - Add dedicated compact `StudioDark` / `StudioLight` theme (`12.5px` body, `11px` headers, `24px` controls, 4-tier surfaces, hairline borders).
   - Add `EditorIcons.h` crisp SDF vector icons.
   - Build the 38px icon Top Bar, `UISplitter`-resizable 3-pane layout, and `Layers` (`UITreeView`) / `Insert` (icon tiles) tabbed left drawer.
   - Wire `--screenshot` into `NoxUIEditor` and **capture & visually inspect screenshot #1** before moving on.
2. **Iteration 2 — Dot-Grid Stage, Zoom-Accurate Picking, Handles & Smart Snap Guides**:
   - Fix inverse pan/zoom coordinate mapping for picking & handles.
   - Add dot-grid backdrop, snap guides, and `Design | Code | Play` segmented mode switcher.
   - **Capture & visually inspect screenshot #2**.
3. **Iteration 3 — Figma/Noesis Inspector Widgets & Theme Tab**:
   - Build custom visual widgets: `AlignmentIconBar`, `AnchorGridPicker` (3×3 visual anchor widget), `TokenSwatchRow`, and the live `Theme` token editor tab.
   - **Capture & visually inspect screenshot #3** (both Dark and Light modes).

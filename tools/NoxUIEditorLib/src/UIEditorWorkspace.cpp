#include "NoxUIEditor/UIEditorWorkspace.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace NoxUI::Editor
{
    namespace
    {
        // Only layout containers expose editable children in Hierarchy & Stage picking.
        // Leaf controls (Button, ProgressBar, ToggleSwitch, Badge, etc.) are atomic — their
        // internal private UILabel is never exposed or accidentally picked.
        bool IsContainerTag(std::string_view tag)
        {
            return tag == "Element" || tag == "VStack" || tag == "HStack" || tag == "Grid" ||
                   tag == "DockPanel" || tag == "Canvas" || tag == "Overlay" ||
                   tag == "WrapBox" || tag == "ScrollView";
        }

        UIElement* FindDeepestEditableAt(UIElement* node, const UIVec2& pos)
        {
            if (!node || !node->IsPaintVisible())
                return nullptr;
            const std::string_view tag = UIRegistry::Get().GetTagName(*node);
            if (IsContainerTag(tag))
            {
                for (auto it = node->GetChildren().rbegin(); it != node->GetChildren().rend(); ++it)
                {
                    if (UIElement* hit = FindDeepestEditableAt(it->get(), pos))
                        return hit;
                }
            }
            return node->GetBounds().Contains(pos) ? node : nullptr;
        }

        // Figma / Noesis Studio-style interactive stage overlay:
        // - Hover outline + crisp blue selection frame + 8 draggable resize handles
        // - Drag-to-move for Canvas children
        // - Middle/Right-drag pan & wheel zoom
        // - Compact pill badge clamped cleanly inside the stage bounds (never clipped off-screen)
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

            bool OnPointerMove(const UIPointerEvent& e) override
            {
                m_LastMouse = e.Position;
                if (m_ActiveHandle == Handle::Pan && m_PanPtr)
                {
                    *m_PanPtr = m_DragStartPan + (e.Position - m_DragStartMouse);
                    ApplyStageTransform();
                    return true;
                }
                if (m_ActiveHandle != Handle::None && m_SelectedPtr)
                {
                    Ref<UIElement> sel = m_SelectedPtr->Lock();
                    if (!sel)
                    {
                        m_ActiveHandle = Handle::None;
                        return false;
                    }
                    const float zoom = (m_ZoomPtr && *m_ZoomPtr > 0.1f) ? *m_ZoomPtr : 1.0f;
                    const UIVec2 delta = (e.Position - m_DragStartMouse) / zoom;

                    if (m_ActiveHandle == Handle::Move)
                    {
                        sel->AnchorOffsets.Left = std::round(m_DragStartOffsets.Left + delta.x);
                        sel->AnchorOffsets.Top = std::round(m_DragStartOffsets.Top + delta.y);
                        return true;
                    }

                    // 8-point resize handle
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
                    if (isCanvasChild)
                    {
                        sel->AnchorOffsets.Left = newOffL;
                        sel->AnchorOffsets.Top = newOffT;
                    }
                    return true;
                }

                // Hover feedback
                if (m_DocRoot)
                    m_Hovered = WeakRef<UIElement>(FindDeepestEditableAt(m_DocRoot, e.Position));
                return false;
            }

            bool OnPointerDown(const UIPointerEvent& e) override
            {
                m_LastMouse = e.Position;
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

                // 1. Check 8 resize handles of currently selected widget first
                if (m_SelectedPtr)
                {
                    if (Ref<UIElement> sel = m_SelectedPtr->Lock(); sel && sel.get() != m_DocRoot)
                    {
                        const Handle h = HitTestHandle(sel->GetBounds(), e.Position);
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

                // 2. Pick widget on canvas
                UIElement* picked = m_DocRoot ? FindDeepestEditableAt(m_DocRoot, e.Position) : nullptr;
                if (m_OnSelect)
                    m_OnSelect(picked);

                // 3. If picked is a direct child of UICanvas, allow immediate drag-to-move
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
                if (m_ActiveHandle != Handle::None)
                {
                    const bool mutated = (m_ActiveHandle != Handle::Pan);
                    m_ActiveHandle = Handle::None;
                    if (mutated && m_OnAfterMutate)
                        m_OnAfterMutate();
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
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                const UIRect stage = GetBounds();
                const UIColor accent = theme.GetToken("Accent", { 0.259f, 0.529f, 0.961f, 1.0f });
                const UIColor muted = theme.GetToken("TextMuted", { 0.58f, 0.62f, 0.69f, 1.0f });

                // Artboard dimensions label neatly above artboard
                if (m_ArtboardFrame)
                {
                    const UIRect ab = m_ArtboardFrame->GetBounds();
                    char abText[64];
                    const int zoomPct = static_cast<int>(std::round((m_ZoomPtr ? *m_ZoomPtr : 1.0f) * 100.0f));
                    std::snprintf(abText, sizeof(abText), "Artboard  %.0f x %.0f  (%d%%)",
                                  static_cast<double>(ab.Width()), static_cast<double>(ab.Height()), zoomPct);
                    const float ly = std::max(stage.Min.y + 4.0f, ab.Min.y - 20.0f);
                    const float lx = std::clamp(ab.Min.x, stage.Min.x + 8.0f, std::max(stage.Min.x + 8.0f, stage.Max.x - 200.0f));
                    drawList.AddText(abText, nullptr, { lx, ly }, 12.5f, muted);
                }

                // Hover outline (subtle)
                Ref<UIElement> sel = m_SelectedPtr ? m_SelectedPtr->Lock() : nullptr;
                if (Ref<UIElement> hov = m_Hovered.Lock(); hov && hov != sel)
                {
                    const UIRect hb = hov->GetBounds();
                    if (hb.Width() > 0.0f && hb.Height() > 0.0f)
                    {
                        drawList.AddRoundedRect(hb.Min, hb.Max, { 0, 0, 0, 0 }, glm::vec4(0.0f),
                                                1.0f, { accent.r, accent.g, accent.b, 0.55f });
                    }
                }

                // Selection outline + 8 handles + clamped pill badge
                if (!sel)
                    return;
                const UIRect sb = sel->GetBounds();
                if (sb.Width() <= 0.0f || sb.Height() <= 0.0f)
                    return;

                drawList.AddRoundedRect(sb.Min, sb.Max, { 0, 0, 0, 0 }, glm::vec4(0.0f), 1.5f, accent);

                if (sel.get() != m_DocRoot)
                {
                    for (int i = 0; i < 8; ++i)
                    {
                        const UIVec2 pt = HandlePos(sb, static_cast<Handle>(i));
                        constexpr float kR = 3.5f;
                        drawList.AddRoundedRect(pt - UIVec2(kR), pt + UIVec2(kR),
                                                { 1.0f, 1.0f, 1.0f, 1.0f }, glm::vec4(1.0f), 1.2f, accent);
                    }
                }

                // Compact Figma-style selection pill, strictly clamped inside stage bounds
                const std::string_view tag = UIRegistry::Get().GetTagName(*sel);
                char badge[128];
                if (!sel->Name.empty())
                    std::snprintf(badge, sizeof(badge), "%.*s #%s  %.0fx%.0f",
                                  static_cast<int>(tag.size()), tag.data(), sel->Name.c_str(),
                                  static_cast<double>(sb.Width()), static_cast<double>(sb.Height()));
                else
                    std::snprintf(badge, sizeof(badge), "%.*s  %.0fx%.0f",
                                  static_cast<int>(tag.size()), tag.data(),
                                  static_cast<double>(sb.Width()), static_cast<double>(sb.Height()));

                constexpr float kBadgeFont = 12.0f;
                const UIVec2 ts = UILabel::MeasureText(badge, nullptr, kBadgeFont);
                const float bw = ts.x + 12.0f;
                const float bh = 20.0f;
                const float bx = std::clamp(sb.Min.x, stage.Min.x + 6.0f, std::max(stage.Min.x + 6.0f, stage.Max.x - bw - 6.0f));
                float by = sb.Min.y - bh - 4.0f;
                if (by < stage.Min.y + 4.0f)
                    by = std::clamp(sb.Min.y + 4.0f, stage.Min.y + 4.0f, std::max(stage.Min.y + 4.0f, stage.Max.y - bh - 4.0f));

                drawList.AddRoundedRect({ bx, by }, { bx + bw, by + bh }, accent, glm::vec4(3.0f));
                drawList.AddText(badge, nullptr, { bx + 6.0f, by + 3.0f }, kBadgeFont, { 1.0f, 1.0f, 1.0f, 1.0f });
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
            UIVec2 m_LastMouse{ 0.0f, 0.0f };
            UIVec2 m_DragStartMouse{ 0.0f, 0.0f };
            UIVec2 m_DragStartSize{ 0.0f, 0.0f };
            UIVec2 m_DragStartPan{ 0.0f, 0.0f };
            UIThickness m_DragStartOffsets{};
        };

        void EditorStageOverlay::HashState(UIStateHasher& h) const
        {
            UIElement::HashState(h);
            Ref<UIElement> sel = m_SelectedPtr ? m_SelectedPtr->Lock() : nullptr;
            Ref<UIElement> hov = m_Hovered.Lock();
            h(static_cast<const void*>(m_DocRoot), static_cast<const void*>(sel.get()), static_cast<const void*>(hov.get()), m_ActiveHandle);
            if (sel) h(sel->GetBounds(), sel->Name);
            if (hov) h(hov->GetBounds());
            if (m_PanPtr) h(*m_PanPtr);
            if (m_ZoomPtr) h(*m_ZoomPtr);
        }

        // Starter templates
        constexpr const char* kTemplates[] = {
            // 0: Settings Menu
            R"(
<DockPanel Name="SettingsScreen" Padding="20" Spacing="12">
    <HStack Name="Header" Dock="Top" Spacing="8" Padding="12, 8" Bg="$Surface1" Radius="6">
        <Label Name="Title" Text="Game Settings" FontSize="20" />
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
        <Label Text="Quality Progress" VAlign="Center" />
        <ProgressBar Name="QualityBar" Progress="0.65" />
    </Grid>
</DockPanel>
)",
            // 1: Game HUD (Canvas with Anchor Presets!)
            R"(
<Canvas Name="GameHUD">
    <VStack Name="HealthBox" Anchor="TopLeft" Margin="16" Padding="12" Spacing="6" Width="240" Bg="$Surface1" Radius="8">
        <HStack Spacing="6">
            <Label Text="HP" FontSize="14" />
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
    <VStack Name="LoginCard" HAlign="Center" VAlign="Center" Width="340" Padding="24" Spacing="12" Bg="$Surface1" Radius="10">
        <Label Text="Welcome Back" FontSize="22" HAlign="Center" />
        <TextInput Name="EmailInput" Placeholder="Email address" />
        <TextInput Name="PassInput" Placeholder="Password" />
        <CheckBox Name="RememberBox" Label="Remember me" Checked="true" />
        <Button Name="SignInBtn" Text="Sign In" Classes="primary" />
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

        // 1. Sleek Top Toolbar
        auto toolbar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
        toolbar->Dock = UIDock::Top;
        toolbar->StyleClass = "TopBar";
        toolbar->DrawBackground = true;
        toolbar->Padding = UIThickness::Symmetric(10.0f, 6.0f);

        auto addBtn = [&](const std::string& label, std::function<void()> fn, bool primary = false) -> Ref<UIButton>
        {
            auto b = MakeUI<UIButton>(label, std::move(fn));
            b->StyleClasses.push_back("compact");
            if (primary) b->StyleVariant = "primary";
            toolbar->AddChild(b);
            return b;
        };

        auto templateDrop = MakeUI<UIDropdown>(
            m_Context,
            std::vector<std::string>{ "Template: Settings", "Template: Game HUD", "Template: Login Card", "Template: Blank Canvas" },
            0,
            [this](int idx) { LoadTemplate(idx); });
        templateDrop->WidthMode = UISizeMode::Fixed;
        templateDrop->FixedSize = { 170.0f, 26.0f };
        toolbar->AddChild(templateDrop);

        m_PathInput = MakeUI<UITextInput>(m_CurrentPath.string(), "screen.nui");
        m_PathInput->WidthMode = UISizeMode::Fixed;
        m_PathInput->FixedSize = { 160.0f, 26.0f };
        toolbar->AddChild(m_PathInput);

        addBtn("Load", [this]() { LoadDocument(m_PathInput->Text); });
        addBtn("Save", [this]() { SaveDocument(m_PathInput->Text); }, true);
        addBtn("Cook", [this]()
        {
            std::filesystem::path p(m_PathInput->Text);
            p.replace_extension(".nuib");
            CookDocument(p);
        });

        addBtn("Undo", [this]() { Undo(); });
        addBtn("Redo", [this]() { Redo(); });

        toolbar->AddChild(MakeUI<UISpacer>(1.0f));

        auto presetDrop = MakeUI<UIDropdown>(
            m_Context,
            std::vector<std::string>{ "Artboard: 800x520", "Artboard: 1280x720", "Artboard: Phone 390x680", "Artboard: Fill" },
            0,
            [this](int idx)
            {
                if (idx == 0) SetArtboardSize(800, 520, "800x520");
                else if (idx == 1) SetArtboardSize(1280, 720, "1280x720");
                else if (idx == 2) SetArtboardSize(390, 680, "390x680");
                else SetArtboardSize(0, 0, "Fill");
            });
        presetDrop->WidthMode = UISizeMode::Fixed;
        presetDrop->FixedSize = { 170.0f, 26.0f };
        toolbar->AddChild(presetDrop);

        addBtn("Reset View", [this]()
        {
            m_StagePan = { 0.0f, 0.0f };
            m_StageZoom = 1.0f;
            if (auto* ov = dynamic_cast<EditorStageOverlay*>(m_StageInteraction.get()))
                ov->ApplyStageTransform();
        });

        m_ModeBtn = addBtn("Design", [this]() { SetDesignMode(!m_DesignMode); }, true);
        m_ThemeBtn = addBtn("Dark", [this]() { SetLightTheme(!m_LightTheme); });

        rootDock->AddChild(toolbar);

        // 2. Bottom Status Bar
        auto statusBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        statusBar->Dock = UIDock::Bottom;
        statusBar->StyleClass = "Surface";
        statusBar->DrawBackground = true;
        statusBar->Padding = UIThickness::Symmetric(10.0f, 4.0f);
        m_StatusLabel = MakeUI<UILabel>("Ready  |  Left-click: Select  |  Drag handles: Resize  |  Right/Middle-drag: Pan  |  Scroll: Zoom  |  Ctrl+Z/Y/D, Del", 12.5f);
        statusBar->AddChild(m_StatusLabel);
        rootDock->AddChild(statusBar);

        // 3. Left Panel: Categorized Palette + Clean Hierarchy
        auto leftPanel = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        leftPanel->Dock = UIDock::Left;
        leftPanel->WidthMode = UISizeMode::Fixed;
        leftPanel->FixedSize = { 240.0f, 0.0f };
        leftPanel->StyleClass = "Panel";
        leftPanel->DrawBackground = true;
        leftPanel->Padding = UIThickness::All(8.0f);

        auto addPaletteGroup = [&](const char* title, std::initializer_list<const char*> tags, bool expanded)
        {
            auto sec = MakeUI<UICollapsingHeader>(title, expanded);
            auto wrap = MakeUI<UIWrapBox>(4.0f, 4.0f);
            for (const char* tag : tags)
            {
                auto b = MakeUI<UIButton>(tag, [this, t = std::string(tag)]() { AddWidgetToSelected(t); });
                b->StyleClasses.push_back("compact");
                wrap->AddChild(b);
            }
            sec->AddContent(wrap);
            leftPanel->AddChild(sec);
        };

        addPaletteGroup("Layouts", { "VStack", "HStack", "Grid", "DockPanel", "Canvas", "Overlay", "ScrollView", "Spacer" }, true);
        addPaletteGroup("Controls", { "Label", "Button", "CheckBox", "ToggleSwitch", "Slider", "DragScalar", "TextInput", "ProgressBar", "Badge", "Separator" }, true);
        leftPanel->AddChild(MakeUI<UISeparator>());

        auto hierHeader = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        hierHeader->AddChild(MakeUI<UILabel>("Hierarchy", 14.5f));
        hierHeader->AddChild(MakeUI<UISpacer>(1.0f));
        auto upBtn = MakeUI<UIButton>("Up", [this]() { MoveSelected(-1); }); upBtn->StyleClasses.push_back("compact");
        auto dnBtn = MakeUI<UIButton>("Dn", [this]() { MoveSelected(1); }); dnBtn->StyleClasses.push_back("compact");
        auto dupBtn = MakeUI<UIButton>("Dup", [this]() { DuplicateSelected(); }); dupBtn->StyleClasses.push_back("compact");
        auto delBtn = MakeUI<UIButton>("Del", [this]() { DeleteSelected(); }); delBtn->StyleClasses = { "danger", "compact" };
        hierHeader->AddChild(upBtn);
        hierHeader->AddChild(dnBtn);
        hierHeader->AddChild(dupBtn);
        hierHeader->AddChild(delBtn);
        leftPanel->AddChild(hierHeader);

        auto hierScroll = MakeUI<UIScrollView>();
        hierScroll->WidthMode = UISizeMode::Fill;
        hierScroll->HeightMode = UISizeMode::Fill;
        m_HierarchyList = MakeUI<UIStackBox>(UIOrientation::Vertical, 2.0f);
        m_HierarchyList->WidthMode = UISizeMode::Fill;
        hierScroll->AddChild(m_HierarchyList);
        leftPanel->AddChild(hierScroll);
        rootDock->AddChild(leftPanel);

        // 4. Right Panel: Categorized Rich Property Inspector
        auto rightPanel = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        rightPanel->Dock = UIDock::Right;
        rightPanel->WidthMode = UISizeMode::Fixed;
        rightPanel->FixedSize = { 310.0f, 0.0f };
        rightPanel->StyleClass = "Panel";
        rightPanel->DrawBackground = true;
        rightPanel->Padding = UIThickness::All(8.0f);

        rightPanel->AddChild(MakeUI<UILabel>("Inspector", 15.0f));
        auto inspScroll = MakeUI<UIScrollView>();
        inspScroll->WidthMode = UISizeMode::Fill;
        inspScroll->HeightMode = UISizeMode::Fill;
        m_InspectorList = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        m_InspectorList->WidthMode = UISizeMode::Fill;
        inspScroll->AddChild(m_InspectorList);
        rightPanel->AddChild(inspScroll);
        rootDock->AddChild(rightPanel);

        // 5. Center Stage: Studio Backdrop + Centered Artboard + Interactive Selection/Handles Overlay
        m_StageContainer = MakeUI<UIOverlayBox>();
        m_StageContainer->WidthMode = UISizeMode::Fill;
        m_StageContainer->HeightMode = UISizeMode::Fill;
        m_StageContainer->DrawBackground = true;
        m_StageContainer->InlineStyle.FillColor = { 0.055f, 0.067f, 0.094f, 1.0f };
        m_StageContainer->ClipChildren = true;

        m_ArtboardFrame = MakeUI<UIElement>();
        m_ArtboardFrame->WidthMode = UISizeMode::Fixed;
        m_ArtboardFrame->HeightMode = UISizeMode::Fixed;
        m_ArtboardFrame->FixedSize = m_ArtboardSize;
        m_ArtboardFrame->HAlign = UIAlignment::Center;
        m_ArtboardFrame->VAlign = UIAlignment::Center;
        m_ArtboardFrame->StyleClass = "Background";
        m_ArtboardFrame->DrawBackground = true;
        m_ArtboardFrame->InlineStyle.BorderThickness = 1.0f;
        m_ArtboardFrame->InlineStyle.BorderToken = "$Border";
        m_ArtboardFrame->InlineStyle.ShadowBlur = 24.0f;
        m_ArtboardFrame->InlineStyle.ShadowColor = { 0.0f, 0.0f, 0.0f, 0.55f };
        m_ArtboardFrame->InlineStyle.ShadowOffset = { 0.0f, 8.0f };
        m_ArtboardFrame->ClipChildren = true;

        m_DocHost = MakeUI<UIOverlayBox>();
        m_DocHost->WidthMode = UISizeMode::Fill;
        m_DocHost->HeightMode = UISizeMode::Fill;
        m_ArtboardFrame->AddChild(m_DocHost);

        m_StageInteraction = MakeUI<EditorStageOverlay>(
            nullptr,
            m_ArtboardFrame.get(),
            &m_Selected,
            &m_StagePan,
            &m_StageZoom,
            [this](UIElement* picked) { SelectElement(picked); },
            [this]() { PushUndoSnapshot(); },
            [this]() { RebuildInspector(); });

        m_StageContainer->AddChild(m_ArtboardFrame);
        m_StageContainer->AddChild(m_StageInteraction);
        rootDock->AddChild(m_StageContainer);

        AddChild(rootDock);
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
        if (!loaded)
        {
            SetStatus("Load failed: " + err);
            return false;
        }
        m_CurrentPath = path;
        m_UndoStack.clear();
        m_RedoStack.clear();
        AttachDocument(loaded);
        SetStatus("Loaded '" + path.string() + "'");
        return true;
    }

    bool UIEditorWorkspace::SaveDocument(const std::filesystem::path& path)
    {
        if (!m_DocRoot)
            return false;
        if (UIMarkup::SaveXmlFile(*m_DocRoot, path))
        {
            m_CurrentPath = path;
            SetStatus("Saved XML to '" + path.string() + "'");
            return true;
        }
        SetStatus("Failed to save '" + path.string() + "'");
        return false;
    }

    bool UIEditorWorkspace::CookDocument(const std::filesystem::path& nuibPath)
    {
        if (!m_DocRoot)
            return false;
        std::vector<uint8_t> bytes;
        if (!UIMarkup::CookToBinary(*m_DocRoot, bytes))
        {
            SetStatus("Cook failed.");
            return false;
        }
        std::ofstream out(nuibPath, std::ios::binary);
        if (!out.is_open())
        {
            SetStatus("Could not write '" + nuibPath.string() + "'");
            return false;
        }
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        SetStatus("Cooked '" + nuibPath.string() + "' (" + std::to_string(bytes.size()) + " bytes)");
        return out.good();
    }

    void UIEditorWorkspace::PushUndoSnapshot()
    {
        if (!m_DocRoot)
            return;
        m_UndoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        if (m_UndoStack.size() > 40)
            m_UndoStack.erase(m_UndoStack.begin());
        m_RedoStack.clear();
    }

    void UIEditorWorkspace::Undo()
    {
        if (m_UndoStack.empty() || !m_DocRoot)
            return;
        m_RedoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        const std::string snap = std::move(m_UndoStack.back());
        m_UndoStack.pop_back();
        if (Ref<UIElement> restored = UIMarkup::LoadXmlString(snap))
            AttachDocument(restored);
        SetStatus("Undo");
    }

    void UIEditorWorkspace::Redo()
    {
        if (m_RedoStack.empty() || !m_DocRoot)
            return;
        m_UndoStack.push_back(UIMarkup::SaveXmlString(*m_DocRoot));
        const std::string snap = std::move(m_RedoStack.back());
        m_RedoStack.pop_back();
        if (Ref<UIElement> restored = UIMarkup::LoadXmlString(snap))
            AttachDocument(restored);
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
        RebuildHierarchy();
        RebuildInspector();
    }

    void UIEditorWorkspace::SetDesignMode(bool designMode)
    {
        if (m_DesignMode == designMode)
            return;
        m_DesignMode = designMode;
        if (m_ModeBtn)
        {
            m_ModeBtn->SetText(m_DesignMode ? "Design" : "Preview");
            m_ModeBtn->StyleVariant = m_DesignMode ? "primary" : "";
        }
        if (m_StageInteraction)
            m_StageInteraction->Visible = m_DesignMode;
        SetStatus(m_DesignMode ? "Design mode: click & drag handles on the artboard." : "Preview mode: interact with live widgets.");
    }

    void UIEditorWorkspace::SetLightTheme(bool light)
    {
        m_LightTheme = light;
        if (m_ThemeBtn)
            m_ThemeBtn->SetText(m_LightTheme ? "Light" : "Dark");
        Ref<UITheme> next = m_LightTheme ? UITheme::CreateLight() : UITheme::CreateDefault();
        if (OnThemeChanged)
            OnThemeChanged(next);
        else if (UIContext* ctx = UIContext::GetCurrent())
            ctx->SetTheme(next);
        SetStatus(m_LightTheme ? "Switched to DefaultLight theme." : "Switched to DefaultDark theme.");
    }

    void UIEditorWorkspace::SetArtboardSize(float w, float h, const char* label)
    {
        m_ArtboardSize = { w, h };
        if (!m_ArtboardFrame)
            return;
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
        if (!m_HierarchyList)
            return;
        m_HierarchyList->ClearChildren();
        if (!m_DocRoot)
            return;

        const UIRegistry& reg = UIRegistry::Get();
        UIElement* sel = m_Selected.Lock().get();

        auto walk = [&](auto& self, UIElement* node, int depth) -> void
        {
            if (!node)
                return;
            const std::string_view tag = reg.GetTagName(*node);
            const bool isCont = IsContainerTag(tag);

            std::string label(static_cast<size_t>(depth) * 2, ' ');
            label += isCont ? "[+] " : " -  ";
            label += std::string(tag);
            if (!node->Name.empty())
                label += " #" + node->Name;

            WeakRef<UIElement> weakNode(node);
            auto row = MakeUI<UIButton>(label, [this, weakNode]()
            {
                if (Ref<UIElement> n = weakNode.Lock())
                    SelectElement(n.get());
            });
            row->WidthMode = UISizeMode::Fill;
            row->StyleClasses.push_back("compact");
            if (node == sel)
                row->StyleVariant = "primary";
            m_HierarchyList->AddChild(row);

            // Never recurse into internal private children of leaf controls!
            if (isCont)
            {
                for (const auto& child : node->GetChildren())
                    self(self, child.get(), depth + 1);
            }
        };
        walk(walk, m_DocRoot.get(), 0);
    }

    void UIEditorWorkspace::RebuildInspector()
    {
        if (!m_InspectorList)
            return;
        m_InspectorList->ClearChildren();

        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel)
        {
            m_InspectorList->AddChild(MakeUI<UILabel>("Click a widget on the artboard to edit it.", 13.5f));
            return;
        }

        UIContext* ctx = m_Context ? m_Context : UIContext::GetCurrent();
        const UIRegistry& reg = UIRegistry::Get();
        const std::string_view tag = reg.GetTagName(*sel);
        WeakRef<UIElement> weakSel(sel);

        // Header badge
        auto hdr = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
        hdr->AddChild(MakeUI<UIBadge>(std::string(tag)));
        auto nameField = MakeUI<UITextInput>(sel->Name, "Widget Name");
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
                std::vector<UIGridLength>{ UIGridLength::Px(92.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 6.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;
            auto lbl = MakeUI<UILabel>(label, 13.0f);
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

        // --- 1. Content Section (widget-specific properties) ---
        auto contentSec = MakeUI<UICollapsingHeader>("Content", true);
        bool hasContent = false;
        if (auto* l = dynamic_cast<UILabel*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(l->Text, "Text");
            ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UILabel*>(t.get())->Text = v; };
            contentSec->AddContent(makeRow("Text", ti));

            auto fs = makeDrag(l->FontSizeOverride, 0.5f, 0.0f, 96.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UILabel*>(t.get())->FontSizeOverride = v; });
            contentSec->AddContent(makeRow("Font Size", fs));
        }
        else if (auto* b = dynamic_cast<UIButton*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(b->GetText(), "Button label");
            ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UIButton*>(t.get())->SetText(v); };
            contentSec->AddContent(makeRow("Text", ti));
        }
        else if (auto* tiW = dynamic_cast<UITextInput*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(tiW->Text, "Value");
            ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UITextInput*>(t.get())->Text = v; };
            contentSec->AddContent(makeRow("Text", ti));

            auto ph = MakeUI<UITextInput>(tiW->Placeholder, "Placeholder");
            ph->WidthMode = UISizeMode::Fill;
            ph->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UITextInput*>(t.get())->Placeholder = v; };
            contentSec->AddContent(makeRow("Placeholder", ph));
        }
        else if (auto* sl = dynamic_cast<UISlider*>(sel.get()))
        {
            hasContent = true;
            auto ds = makeDrag(sl->Value, 0.01f, sl->Min, sl->Max, "{:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UISlider*>(t.get())->Value = v; });
            contentSec->AddContent(makeRow("Value", ds));
        }
        else if (auto* pb = dynamic_cast<UIProgressBar*>(sel.get()))
        {
            hasContent = true;
            auto ds = makeDrag(pb->GetFraction(), 0.01f, 0.0f, 1.0f, "{:.2f}",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UIProgressBar*>(t.get())->SetFraction(v); });
            contentSec->AddContent(makeRow("Progress", ds));
        }
        else if (auto* sw = dynamic_cast<UIToggleSwitch*>(sel.get()))
        {
            hasContent = true;
            auto tg = MakeUI<UIToggleSwitch>("", sw->IsChecked(), [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UIToggleSwitch*>(t.get())->SetChecked(v); });
            contentSec->AddContent(makeRow("Checked", tg));
        }
        else if (auto* cb = dynamic_cast<UICheckBox*>(sel.get()))
        {
            hasContent = true;
            auto ti = MakeUI<UITextInput>(cb->Label, "Label");
            ti->WidthMode = UISizeMode::Fill;
            ti->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) static_cast<UICheckBox*>(t.get())->Label = v; };
            contentSec->AddContent(makeRow("Label", ti));
            auto tg = MakeUI<UIToggleSwitch>("", cb->Checked, [weakSel](bool v) { if (auto t = weakSel.Lock()) static_cast<UICheckBox*>(t.get())->Checked = v; });
            contentSec->AddContent(makeRow("Checked", tg));
        }
        else if (auto* stack = dynamic_cast<UIStackBox*>(sel.get()))
        {
            hasContent = true;
            auto ds = makeDrag(stack->Spacing, 0.5f, 0.0f, 64.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) static_cast<UIStackBox*>(t.get())->Spacing = v; });
            contentSec->AddContent(makeRow("Spacing", ds));
        }
        else if (auto* grid = dynamic_cast<UIGrid*>(sel.get()))
        {
            hasContent = true;
            std::string colsStr;
            reg.GetProperty(*grid, "Columns", colsStr);
            auto ci = MakeUI<UITextInput>(colsStr, "Auto, *");
            ci->WidthMode = UISizeMode::Fill;
            ci->OnChanged = [weakSel](const std::string& v) { if (auto t = weakSel.Lock()) UIRegistry::Get().SetProperty(*t, "Columns", v); };
            contentSec->AddContent(makeRow("Columns", ci));

            auto gap = makeDrag(grid->ColumnSpacing, 0.5f, 0.0f, 48.0f, "{:.0f} px",
                [weakSel](float v) { if (auto t = weakSel.Lock()) { auto* g = static_cast<UIGrid*>(t.get()); g->ColumnSpacing = v; g->RowSpacing = v; } });
            contentSec->AddContent(makeRow("Gap", gap));
        }
        if (hasContent)
            m_InspectorList->AddChild(contentSec);

        // --- 2. Layout & Positioning Section ---
        auto layoutSec = MakeUI<UICollapsingHeader>("Layout", true);

        // Width & Height
        auto sizeRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        auto wMode = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Auto", "Fixed", "Fill" }, static_cast<int>(sel->WidthMode),
            [weakSel](int idx) { if (auto t = weakSel.Lock()) t->WidthMode = static_cast<UISizeMode>(idx); });
        wMode->WidthMode = UISizeMode::Fixed; wMode->FixedSize = { 76.0f, 24.0f };
        auto wVal = makeDrag(sel->FixedSize.x > 0.0f ? sel->FixedSize.x : sel->GetBounds().Width(), 1.0f, 0.0f, 2000.0f, "{:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->WidthMode = UISizeMode::Fixed; t->FixedSize.x = v; } });
        wVal->WidthMode = UISizeMode::Fill;
        sizeRow->AddChild(wMode);
        sizeRow->AddChild(wVal);
        layoutSec->AddContent(makeRow("Width", sizeRow));

        auto hRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        auto hMode = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Auto", "Fixed", "Fill" }, static_cast<int>(sel->HeightMode),
            [weakSel](int idx) { if (auto t = weakSel.Lock()) t->HeightMode = static_cast<UISizeMode>(idx); });
        hMode->WidthMode = UISizeMode::Fixed; hMode->FixedSize = { 76.0f, 24.0f };
        auto hVal = makeDrag(sel->FixedSize.y > 0.0f ? sel->FixedSize.y : sel->GetBounds().Height(), 1.0f, 0.0f, 2000.0f, "{:.0f}",
            [weakSel](float v) { if (auto t = weakSel.Lock()) { t->HeightMode = UISizeMode::Fixed; t->FixedSize.y = v; } });
        hVal->WidthMode = UISizeMode::Fill;
        hRow->AddChild(hMode);
        hRow->AddChild(hVal);
        layoutSec->AddContent(makeRow("Height", hRow));

        // HAlign / VAlign
        auto hAlign = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Start", "Center", "End", "Stretch" }, static_cast<int>(sel->HAlign),
            [weakSel](int idx) { if (auto t = weakSel.Lock()) t->HAlign = static_cast<UIAlignment>(idx); });
        layoutSec->AddContent(makeRow("H Align", hAlign));

        auto vAlign = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Start", "Center", "End", "Stretch" }, static_cast<int>(sel->VAlign),
            [weakSel](int idx) { if (auto t = weakSel.Lock()) t->VAlign = static_cast<UIAlignment>(idx); });
        layoutSec->AddContent(makeRow("V Align", vAlign));

        // Padding & Margin
        auto padDrag = makeDrag(sel->Padding.Left, 0.5f, 0.0f, 64.0f, "{:.0f} px",
            [weakSel](float v) { if (auto t = weakSel.Lock()) t->Padding = UIThickness::All(v); });
        layoutSec->AddContent(makeRow("Padding", padDrag));

        auto marDrag = makeDrag(sel->Margin.Left, 0.5f, 0.0f, 64.0f, "{:.0f} px",
            [weakSel](float v) { if (auto t = weakSel.Lock()) t->Margin = UIThickness::All(v); });
        layoutSec->AddContent(makeRow("Margin", marDrag));

        // Contextual parent properties (Dock / Anchor)
        if (sel->GetParent() && dynamic_cast<UIDockPanel*>(sel->GetParent()) != nullptr)
        {
            auto dockDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Left", "Top", "Right", "Bottom", "Fill" }, static_cast<int>(sel->Dock),
                [weakSel](int idx) { if (auto t = weakSel.Lock()) t->Dock = static_cast<UIDock>(idx); });
            layoutSec->AddContent(makeRow("Dock", dockDrop));
        }
        if (sel->GetParent() && dynamic_cast<UICanvas*>(sel->GetParent()) != nullptr)
        {
            auto anchorDrop = MakeUI<UIDropdown>(ctx,
                std::vector<std::string>{ "TopLeft", "TopCenter", "TopRight", "CenterLeft", "Center", "CenterRight",
                                          "BottomLeft", "BottomCenter", "BottomRight", "TopWide", "BottomWide", "FullRect" },
                0,
                [weakSel](int idx)
                {
                    if (auto t = weakSel.Lock())
                    {
                        static constexpr UIAnchorPreset kMap[] = {
                            UIAnchorPreset::TopLeft, UIAnchorPreset::TopCenter, UIAnchorPreset::TopRight,
                            UIAnchorPreset::CenterLeft, UIAnchorPreset::Center, UIAnchorPreset::CenterRight,
                            UIAnchorPreset::BottomLeft, UIAnchorPreset::BottomCenter, UIAnchorPreset::BottomRight,
                            UIAnchorPreset::TopWide, UIAnchorPreset::BottomWide, UIAnchorPreset::FullRect
                        };
                        if (idx >= 0 && idx < 12) t->SetAnchorPreset(kMap[idx], t->AnchorOffsets);
                    }
                });
            layoutSec->AddContent(makeRow("Anchor", anchorDrop));
        }

        auto visDrop = MakeUI<UIDropdown>(ctx, std::vector<std::string>{ "Visible", "Hidden", "Collapsed" }, static_cast<int>(sel->Visibility),
            [weakSel](int idx) { if (auto t = weakSel.Lock()) t->Visibility = static_cast<UIVisibility>(idx); });
        layoutSec->AddContent(makeRow("Visibility", visDrop));

        m_InspectorList->AddChild(layoutSec);

        // --- 3. Appearance Section (ColorEdit, Radius, Opacity, Quick Class Chips) ---
        auto appSec = MakeUI<UICollapsingHeader>("Appearance", true);

        auto bgToggle = MakeUI<UIToggleSwitch>("", sel->DrawBackground, [weakSel](bool v)
        {
            if (auto t = weakSel.Lock()) t->DrawBackground = v;
        });
        appSec->AddContent(makeRow("Background", bgToggle));

        const UIColor initFill = sel->InlineStyle.FillColor.value_or(UIColor{ 0.125f, 0.145f, 0.200f, 1.0f });
        auto fillEdit = MakeUI<UIColorEdit>(ctx, initFill, [weakSel](const UIColor& c)
        {
            if (auto t = weakSel.Lock())
            {
                t->DrawBackground = true;
                t->InlineStyle.FillToken.clear();
                t->InlineStyle.FillColor = c;
            }
        });
        appSec->AddContent(makeRow("Fill Color", fillEdit));

        const float initRad = sel->InlineStyle.CornerRadius ? sel->InlineStyle.CornerRadius->TopLeft : 4.0f;
        auto radDrag = makeDrag(initRad, 0.5f, 0.0f, 64.0f, "{:.0f} px",
            [weakSel](float v) { if (auto t = weakSel.Lock()) t->InlineStyle.CornerRadius = UICornerRadius::All(v); });
        appSec->AddContent(makeRow("Radius", radDrag));

        auto opSlider = MakeUI<UISlider>(sel->Opacity, 0.0f, 1.0f, [weakSel](float v)
        {
            if (auto t = weakSel.Lock()) t->Opacity = v;
        });
        appSec->AddContent(makeRow("Opacity", opSlider));

        // Quick style class chips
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
                    if (name == "primary")
                        t->StyleVariant = (t->StyleVariant == "primary") ? "" : "primary";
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

    void UIEditorWorkspace::AddWidgetToSelected(std::string_view tagName)
    {
        Ref<UIElement> created = UIRegistry::Get().Create(tagName);
        if (!created)
            return;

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

        // If selected element is a leaf control, insert into its parent container instead!
        Ref<UIElement> target = m_Selected.Lock();
        if (target && !IsContainerTag(UIRegistry::Get().GetTagName(*target)) && target->GetParent())
            target = Ref<UIElement>(target->GetParent());
        if (!target)
            target = m_DocRoot;
        if (!target)
            return;

        target->AddChild(created);
        SelectElement(created.get());
        SetStatus("Added <" + std::string(tagName) + ">");
    }

    void UIEditorWorkspace::DuplicateSelected()
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || sel == m_DocRoot || !sel->GetParent())
            return;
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
            SetStatus("Duplicated widget.");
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
        SetStatus("Deleted selected widget.");
    }

    void UIEditorWorkspace::MoveSelected(int delta)
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || !sel->GetParent())
            return;
        UIElement* parent = sel->GetParent();
        const auto& kids = parent->GetChildren();
        int idx = -1;
        for (int i = 0; i < static_cast<int>(kids.size()); ++i)
            if (kids[i] == sel) { idx = i; break; }
        const int targetIdx = idx + delta;
        if (idx < 0 || targetIdx < 0 || targetIdx >= static_cast<int>(kids.size()))
            return;

        PushUndoSnapshot();
        std::vector<Ref<UIElement>> reordered = kids;
        std::swap(reordered[idx], reordered[targetIdx]);
        parent->ClearChildren();
        for (const auto& c : reordered)
            parent->AddChild(c);
        RebuildHierarchy();
        SetStatus(delta < 0 ? "Moved widget up." : "Moved widget down.");
    }

    void UIEditorWorkspace::SetStatus(std::string msg)
    {
        if (m_StatusLabel)
            m_StatusLabel->Text = std::move(msg);
    }

    void UIEditorWorkspace::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(m_DesignMode, m_LightTheme, m_ArtboardSize, m_StagePan, m_StageZoom,
          m_CurrentPath.string(), static_cast<const void*>(m_Selected.Lock().get()));
    }
}

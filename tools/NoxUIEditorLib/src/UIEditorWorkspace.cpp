#include "NoxUIEditor/UIEditorWorkspace.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace NoxUI::Editor
{
    namespace
    {
        // Transparent click-catcher over the canvas in Design mode so clicking any widget selects it
        // instead of triggering its normal runtime click handler.
        class CanvasDesignOverlay : public UIElement
        {
        public:
            NOXUI_STATE_HASH(CanvasDesignOverlay)
            CanvasDesignOverlay(UIElement* docHost, std::function<void(UIElement*)> onPick)
                : m_DocHost(docHost), m_OnPick(std::move(onPick))
            {
                HitTestMode = UIHitTestMode::Self;
                DrawBackground = false;
                WidthMode = UISizeMode::Fill;
                HeightMode = UISizeMode::Fill;
            }

            bool OnPointerDown(const UIPointerEvent& e) override
            {
                if (e.Button != UIMouseButton::Left || !m_DocHost)
                    return false;
                // Deepest visible element under cursor (even PassThrough containers!)
                UIElement* picked = FindDeepestAt(m_DocHost, e.Position);
                if (m_OnPick)
                    m_OnPick(picked);
                return true;
            }

        private:
            static UIElement* FindDeepestAt(UIElement* node, const UIVec2& pos)
            {
                if (!node || !node->IsPaintVisible())
                    return nullptr;
                for (auto it = node->GetChildren().rbegin(); it != node->GetChildren().rend(); ++it)
                {
                    if (UIElement* hit = FindDeepestAt(it->get(), pos))
                        return hit;
                }
                return node->GetBounds().Contains(pos) ? node : nullptr;
            }

            UIElement* m_DocHost = nullptr;
            std::function<void(UIElement*)> m_OnPick;
        };

        void CanvasDesignOverlay::HashState(UIStateHasher& h) const
        {
            UIElement::HashState(h);
            h(static_cast<const void*>(m_DocHost));
        }

        constexpr const char* kStarterNui = R"(
<DockPanel Name="RootScreen" Padding="16" Spacing="10">
    <HStack Name="HeaderBar" Dock="Top" Spacing="8" Padding="10, 8" Bg="$Surface1" Radius="6">
        <Label Name="Title" Text="NoxUI Visual Editor" FontSize="20" />
        <Spacer />
        <Badge Text="Live" />
        <Button Name="PrimaryAction" Text="Play" Classes="primary compact" />
    </HStack>
    <Grid Name="SettingsGrid" Columns="Auto, *" Gap="10" AutoFlow="true" Padding="14" Bg="$Surface1" Radius="6">
        <Label Text="Master Volume" VAlign="Center" />
        <Slider Name="VolumeSlider" Value="0.75" Min="0" Max="1" />
        <Label Text="Player Name" VAlign="Center" />
        <TextInput Name="PlayerName" Text="Commander" Placeholder="Enter name..." />
        <Label Text="Enable Bloom" VAlign="Center" />
        <ToggleSwitch Name="BloomToggle" Checked="true" />
    </Grid>
</DockPanel>
)";
    }

    UIEditorWorkspace::UIEditorWorkspace()
    {
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
        StyleClass = "Background";
        DrawBackground = true;
        BuildChrome();
        NewDocument();
    }

    void UIEditorWorkspace::BuildChrome()
    {
        auto rootDock = MakeUI<UIDockPanel>(true, 0.0f);
        rootDock->WidthMode = UISizeMode::Fill;
        rootDock->HeightMode = UISizeMode::Fill;

        // 1. Top Toolbar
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

        addBtn("New", [this]() { NewDocument(); });
        m_PathInput = MakeUI<UITextInput>(m_CurrentPath.string(), "path/to/screen.nui");
        m_PathInput->WidthMode = UISizeMode::Fixed;
        m_PathInput->FixedSize = { 210.0f, 26.0f };
        toolbar->AddChild(m_PathInput);

        addBtn("Load", [this]() { LoadDocument(m_PathInput->Text); });
        addBtn("Save .nui", [this]() { SaveDocument(m_PathInput->Text); }, true);
        addBtn("Cook .nuib", [this]()
        {
            std::filesystem::path p(m_PathInput->Text);
            p.replace_extension(".nuib");
            CookDocument(p);
        });

        toolbar->AddChild(MakeUI<UISpacer>(1.0f));

        auto setPreset = [this](float w, float h, const char* name)
        {
            m_CanvasPreset = { w, h };
            if (w <= 0.0f || h <= 0.0f)
            {
                m_CanvasFrame->WidthMode = UISizeMode::Fill;
                m_CanvasFrame->HeightMode = UISizeMode::Fill;
            }
            else
            {
                m_CanvasFrame->WidthMode = UISizeMode::Fixed;
                m_CanvasFrame->HeightMode = UISizeMode::Fixed;
                m_CanvasFrame->FixedSize = { w, h };
            }
            SetStatus(std::string("Viewport: ") + name);
        };
        addBtn("Fill", [setPreset]() { setPreset(0, 0, "Fill"); });
        addBtn("720p", [setPreset]() { setPreset(1280, 720, "1280x720"); });
        addBtn("Phone", [setPreset]() { setPreset(390, 700, "390x700"); });

        m_ModeBtn = addBtn("Mode: Design", [this]() { SetDesignMode(!m_DesignMode); });
        m_ThemeBtn = addBtn("Theme: Dark", [this]() { SetLightTheme(!m_LightTheme); });

        rootDock->AddChild(toolbar);

        // 2. Bottom Status Bar
        auto statusBar = MakeUI<UIStackBox>(UIOrientation::Horizontal, 8.0f);
        statusBar->Dock = UIDock::Bottom;
        statusBar->StyleClass = "Surface";
        statusBar->DrawBackground = true;
        statusBar->Padding = UIThickness::Symmetric(10.0f, 4.0f);
        m_StatusLabel = MakeUI<UILabel>("Ready — click any widget on the canvas or hierarchy to inspect.", 13.5f);
        statusBar->AddChild(m_StatusLabel);
        rootDock->AddChild(statusBar);

        // 3. Left Panel: Palette + Hierarchy
        auto leftPanel = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        leftPanel->Dock = UIDock::Left;
        leftPanel->WidthMode = UISizeMode::Fixed;
        leftPanel->FixedSize = { 250.0f, 0.0f };
        leftPanel->StyleClass = "Panel";
        leftPanel->DrawBackground = true;
        leftPanel->Padding = UIThickness::All(8.0f);

        leftPanel->AddChild(MakeUI<UILabel>("Widget Palette", 15.0f));
        auto paletteWrap = MakeUI<UIWrapBox>(4.0f, 4.0f);
        for (const char* tag : { "VStack", "HStack", "Grid", "DockPanel", "Canvas", "Overlay", "Spacer",
                                 "Label", "Button", "CheckBox", "ToggleSwitch", "Slider", "DragScalar",
                                 "TextInput", "ProgressBar", "Badge", "Separator" })
        {
            auto b = MakeUI<UIButton>(tag, [this, t = std::string(tag)]() { AddWidgetToSelected(t); });
            b->StyleClasses.push_back("compact");
            paletteWrap->AddChild(b);
        }
        leftPanel->AddChild(paletteWrap);
        leftPanel->AddChild(MakeUI<UISeparator>());

        auto hierHeader = MakeUI<UIStackBox>(UIOrientation::Horizontal, 4.0f);
        hierHeader->AddChild(MakeUI<UILabel>("Hierarchy", 15.0f));
        hierHeader->AddChild(MakeUI<UISpacer>(1.0f));
        auto upBtn = MakeUI<UIButton>("Up", [this]() { MoveSelected(-1); }); upBtn->StyleClasses.push_back("compact");
        auto dnBtn = MakeUI<UIButton>("Dn", [this]() { MoveSelected(1); }); dnBtn->StyleClasses.push_back("compact");
        auto delBtn = MakeUI<UIButton>("Del", [this]() { DeleteSelected(); }); delBtn->StyleClasses = { "danger", "compact" };
        hierHeader->AddChild(upBtn);
        hierHeader->AddChild(dnBtn);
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

        // 4. Right Panel: Auto-Generated Property Inspector
        auto rightPanel = MakeUI<UIStackBox>(UIOrientation::Vertical, 6.0f);
        rightPanel->Dock = UIDock::Right;
        rightPanel->WidthMode = UISizeMode::Fixed;
        rightPanel->FixedSize = { 300.0f, 0.0f };
        rightPanel->StyleClass = "Panel";
        rightPanel->DrawBackground = true;
        rightPanel->Padding = UIThickness::All(8.0f);

        rightPanel->AddChild(MakeUI<UILabel>("Property Inspector", 15.0f));
        auto inspScroll = MakeUI<UIScrollView>();
        inspScroll->WidthMode = UISizeMode::Fill;
        inspScroll->HeightMode = UISizeMode::Fill;
        m_InspectorList = MakeUI<UIStackBox>(UIOrientation::Vertical, 4.0f);
        m_InspectorList->WidthMode = UISizeMode::Fill;
        inspScroll->AddChild(m_InspectorList);
        rightPanel->AddChild(inspScroll);
        rootDock->AddChild(rightPanel);

        // 5. Center Panel: WYSIWYG Canvas
        auto canvasOuter = MakeUI<UIOverlayBox>();
        canvasOuter->WidthMode = UISizeMode::Fill;
        canvasOuter->HeightMode = UISizeMode::Fill;
        canvasOuter->Padding = UIThickness::All(12.0f);
        canvasOuter->ClipChildren = true;

        m_CanvasFrame = MakeUI<UIElement>();
        m_CanvasFrame->WidthMode = UISizeMode::Fill;
        m_CanvasFrame->HeightMode = UISizeMode::Fill;
        m_CanvasFrame->HAlign = UIAlignment::Center;
        m_CanvasFrame->VAlign = UIAlignment::Center;
        m_CanvasFrame->StyleClass = "Surface";
        m_CanvasFrame->DrawBackground = true;
        m_CanvasFrame->InlineStyle.BorderThickness = 1.0f;
        m_CanvasFrame->InlineStyle.BorderToken = "$Border";
        m_CanvasFrame->ClipChildren = true;

        m_CanvasHost = MakeUI<UIOverlayBox>();
        m_CanvasHost->WidthMode = UISizeMode::Fill;
        m_CanvasHost->HeightMode = UISizeMode::Fill;
        m_CanvasFrame->AddChild(m_CanvasHost);

        m_GizmoOverlay = MakeUI<UIInspectorOverlay>();
        canvasOuter->AddChild(m_CanvasFrame);
        canvasOuter->AddChild(m_GizmoOverlay);
        rootDock->AddChild(canvasOuter);

        AddChild(rootDock);
    }

    void UIEditorWorkspace::NewDocument()
    {
        std::string err;
        m_DocRoot = UIMarkup::LoadXmlString(kStarterNui, &err);
        if (!m_DocRoot)
            m_DocRoot = MakeUI<UIStackBox>(UIOrientation::Vertical, 8.0f);
        m_DocRoot->WidthMode = UISizeMode::Fill;
        m_DocRoot->HeightMode = UISizeMode::Fill;

        m_CanvasHost->ClearChildren();
        m_CanvasHost->AddChild(m_DocRoot);
        if (m_DesignMode)
        {
            m_CanvasHost->AddChild(MakeUI<CanvasDesignOverlay>(m_DocRoot.get(), [this](UIElement* picked)
            {
                if (picked)
                    SelectElement(picked);
            }));
        }

        SelectElement(m_DocRoot.get());
        SetStatus("Created new starter document.");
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
        m_DocRoot = loaded;
        m_DocRoot->WidthMode = UISizeMode::Fill;
        m_DocRoot->HeightMode = UISizeMode::Fill;

        m_CanvasHost->ClearChildren();
        m_CanvasHost->AddChild(m_DocRoot);
        if (m_DesignMode)
        {
            m_CanvasHost->AddChild(MakeUI<CanvasDesignOverlay>(m_DocRoot.get(), [this](UIElement* picked)
            {
                if (picked)
                    SelectElement(picked);
            }));
        }
        SelectElement(m_DocRoot.get());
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

    void UIEditorWorkspace::SelectElement(UIElement* element)
    {
        m_Selected = WeakRef<UIElement>(element);
        if (m_GizmoOverlay)
        {
            m_GizmoOverlay->Target = m_Selected;
            m_GizmoOverlay->Visible = m_DesignMode && element != nullptr;
        }
        RebuildHierarchy();
        RebuildInspector();
    }

    void UIEditorWorkspace::SetDesignMode(bool designMode)
    {
        if (m_DesignMode == designMode)
            return;
        m_DesignMode = designMode;
        if (m_ModeBtn)
            m_ModeBtn->SetText(m_DesignMode ? "Mode: Design" : "Mode: Preview");

        m_CanvasHost->ClearChildren();
        if (m_DocRoot)
            m_CanvasHost->AddChild(m_DocRoot);
        if (m_DesignMode && m_DocRoot)
        {
            m_CanvasHost->AddChild(MakeUI<CanvasDesignOverlay>(m_DocRoot.get(), [this](UIElement* picked)
            {
                if (picked)
                    SelectElement(picked);
            }));
        }
        if (m_GizmoOverlay)
            m_GizmoOverlay->Visible = m_DesignMode && !m_Selected.Expired();
        SetStatus(m_DesignMode ? "Design mode: click canvas widgets to select." : "Preview mode: interact with live widgets.");
    }

    void UIEditorWorkspace::SetLightTheme(bool light)
    {
        m_LightTheme = light;
        if (m_ThemeBtn)
            m_ThemeBtn->SetText(m_LightTheme ? "Theme: Light" : "Theme: Dark");
        Ref<UITheme> next = m_LightTheme ? UITheme::CreateLight() : UITheme::CreateDefault();
        if (OnThemeChanged)
            OnThemeChanged(next);
        else if (UIContext* ctx = UIContext::GetCurrent())
            ctx->SetTheme(next);
        SetStatus(m_LightTheme ? "Switched to DefaultLight theme." : "Switched to DefaultDark theme.");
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
            std::string label(static_cast<size_t>(depth) * 2, ' ');
            label += "<" + std::string(reg.GetTagName(*node)) + ">";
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

            for (const auto& child : node->GetChildren())
                self(self, child.get(), depth + 1);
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
            m_InspectorList->AddChild(MakeUI<UILabel>("No widget selected.", 14.0f));
            return;
        }

        const UIRegistry& reg = UIRegistry::Get();
        const std::string_view tag = reg.GetTagName(*sel);
        auto hdr = MakeUI<UILabel>("<" + std::string(tag) + ">", 16.0f);
        m_InspectorList->AddChild(hdr);
        m_InspectorList->AddChild(MakeUI<UISeparator>());

        const auto props = reg.GetAllProperties(tag);
        WeakRef<UIElement> weakSel(sel);

        for (const UIPropertyDesc& prop : props)
        {
            auto row = MakeUI<UIGrid>(
                std::vector<UIGridLength>{ UIGridLength::Px(105.0f), UIGridLength::Star(1.0f) },
                std::vector<UIGridLength>{}, 6.0f, 2.0f);
            row->AutoFlow = true;
            row->WidthMode = UISizeMode::Fill;

            auto nameLbl = MakeUI<UILabel>(prop.Name, 13.5f);
            nameLbl->VAlign = UIAlignment::Center;
            row->AddChild(nameLbl);

            const std::string currentVal = prop.GetString ? prop.GetString(*sel) : std::string();
            if (prop.Kind == UIPropKind::Bool)
            {
                auto cb = MakeUI<UICheckBox>("", currentVal == "true", [this, weakSel, propName = prop.Name](bool checked)
                {
                    if (Ref<UIElement> target = weakSel.Lock())
                    {
                        UIRegistry::Get().SetProperty(*target, propName, checked ? "true" : "false");
                        SetStatus("Set " + propName + " = " + (checked ? "true" : "false"));
                    }
                });
                row->AddChild(cb);
            }
            else
            {
                auto input = MakeUI<UITextInput>(currentVal, "");
                input->WidthMode = UISizeMode::Fill;
                auto applyVal = [this, weakSel, propName = prop.Name](const std::string& val)
                {
                    if (Ref<UIElement> target = weakSel.Lock())
                    {
                        if (UIRegistry::Get().SetProperty(*target, propName, val))
                        {
                            SetStatus("Set " + propName + " = " + val);
                            if (propName == "Name")
                                RebuildHierarchy();
                        }
                    }
                };
                input->OnSubmit = applyVal;
                input->OnChanged = applyVal;
                row->AddChild(input);
            }
            m_InspectorList->AddChild(row);
        }
    }

    void UIEditorWorkspace::AddWidgetToSelected(std::string_view tagName)
    {
        Ref<UIElement> created = UIRegistry::Get().Create(tagName);
        if (!created)
            return;

        // Give newly created widgets friendly defaults
        if (auto* lbl = dynamic_cast<UILabel*>(created.get())) lbl->Text = "Label";
        else if (auto* btn = dynamic_cast<UIButton*>(created.get())) btn->SetText("Button");
        else if (auto* cb = dynamic_cast<UICheckBox*>(created.get())) cb->Label = "CheckBox";
        else if (auto* badge = dynamic_cast<UIBadge*>(created.get())) badge->SetText("Badge");
        else if (auto* grid = dynamic_cast<UIGrid*>(created.get()))
        {
            grid->ColumnDefs = { UIGridLength::Star(1.0f), UIGridLength::Star(1.0f) };
            grid->AutoFlow = true;
        }

        Ref<UIElement> parent = m_Selected.Lock();
        if (!parent)
            parent = m_DocRoot;
        if (!parent)
            return;

        parent->AddChild(created);
        SelectElement(created.get());
        SetStatus("Added <" + std::string(tagName) + ">");
    }

    void UIEditorWorkspace::DeleteSelected()
    {
        Ref<UIElement> sel = m_Selected.Lock();
        if (!sel || sel == m_DocRoot || !sel->GetParent())
        {
            SetStatus("Cannot delete document root.");
            return;
        }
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
        {
            if (kids[i] == sel) { idx = i; break; }
        }
        const int targetIdx = idx + delta;
        if (idx < 0 || targetIdx < 0 || targetIdx >= static_cast<int>(kids.size()))
            return;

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
        h(m_DesignMode, m_LightTheme, m_CanvasPreset, m_CurrentPath.string(), static_cast<const void*>(m_Selected.Lock().get()));
    }
}

#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <NoxUI/NoxUI.h>

namespace NoxUI::Editor
{
    class StudioIconButton;

    enum class EditorViewMode : uint8_t
    {
        Design = 0,
        Code,
        Play
    };

    struct UIEditorOptions
    {
        // True when hosted inside a game engine editor (hides standalone demo templates, raw file-path bar,
        // and Dark/Light theme switcher so the workspace blends natively with the host editor).
        bool EmbeddedMode = false;
        // True for standalone NoxUIEditor (loads showcase template on startup); false starts with a clean blank canvas.
        bool LoadDefaultTemplate = true;
    };

    // Embeddable Visual UI Editor built on UIDockSpace (movable/dockable/floatable panels,
    // viewport adorners & direct resize, keyframe Animation Timeline, Design-Time DataContext bindings, and Resources/CSS).
    class UIEditorWorkspace : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIEditorWorkspace)
        explicit UIEditorWorkspace(UIContext* context = nullptr, UIEditorOptions options = {});

        void SetContext(UIContext* context) { m_Context = context; if (m_DockSpace) m_DockSpace->SetContext(context); }

        void LoadTemplate(int templateIndex);
        void NewDocument() { LoadTemplate(0); }
        bool LoadDocument(const std::filesystem::path& path);
        bool SaveDocument(const std::filesystem::path& path);
        bool CookDocument(const std::filesystem::path& nuibPath);

        const Ref<UIElement>& GetDocumentRoot() const { return m_DocRoot; }
        const std::filesystem::path& GetCurrentPath() const { return m_CurrentPath; }
        void SetProjectAssetRoot(const std::filesystem::path& root) { m_ProjectAssetRoot = root; }
        const std::filesystem::path& GetProjectAssetRoot() const { return m_ProjectAssetRoot; }
        UIElement* GetSelected() const { return m_Selected.Lock().get(); }
        void SelectElement(UIElement* element);
        void FocusDockPanel(const std::string& title);
        // The dock's panels by title, in the default layout's order (a host's Window menu lists them).
        std::vector<std::string> GetDockPanelTitles() const;
        // Every panel back where the default layout has it (a closed one too).
        void ResetDockLayout();

        void SetViewMode(EditorViewMode mode);
        EditorViewMode GetViewMode() const { return m_ViewMode; }

        // Fullscreen Live Preview (F5 to toggle, Esc to exit) hides all editor chrome and stretches the live document edge-to-edge.
        void SetFullscreenPreview(bool enabled);
        bool IsFullscreenPreview() const { return m_FullscreenPreview; }
        void SetPreviewScaleMode(bool autoScale, float scaleMultiplier = 1.0f);
        UIScaleBox* GetFullscreenScaleBox() const { return m_FullscreenScaleBox.get(); }
        void ReplayIntroAnimation();

        void SetLightTheme(bool light);
        bool IsLightTheme() const { return m_LightTheme; }
        bool IsAnimating() const
        {
            if (m_Storyboard.Playing || m_LaunchAnimActive || m_OmbrasMoodAnimating ||
                m_VitalsAnimating || m_HeroFadeAnimating || m_PreviewToastTimer > 0.0f)
                return true;
            for (const auto& sb : m_ExtraStoryboards)
                if (sb.Playing) return true;
            return HasActiveAnimatedWidgets(m_DocRoot.get());
        }

        UIStoryboard& GetStoryboard() { return m_Storyboard; }
        UIStoryboard& ActiveStoryboard();
        UIDataContext& GetDataContext() { return m_DataContext; }
        void ApplyDataContext();
        void EvaluateStoryboardAt(float timeSeconds);

        void Undo();
        void Redo();
        void DuplicateSelected();
        void DeleteSelected();

        bool OnKeyDown(const UIKeyEvent& e) override;

        // Accessors for interactive testing and host integration
        const Ref<UIElement>& GetArtboardFrame() const { return m_ArtboardFrame; }
        const Ref<UIElement>& GetStageOverlay() const { return m_StageInteraction; }
        const Ref<UIDockSpace>& GetDockSpace() const { return m_DockSpace; }
        const Ref<UIStackBox>& GetActivityRail() const { return m_ActivityRail; }
        const Ref<UIStackBox>& GetPaletteList() const { return m_PaletteList; }
        const Ref<UIStackBox>& GetInspectorList() const { return m_InspectorList; }

        std::function<void(const Ref<UITheme>&)> OnThemeChanged;
        std::function<void(const std::filesystem::path&)> OnDocumentSaved;
        std::function<void()> OnModified;

    protected:
        void OnUpdate(float dt) override;

    private:
        void BuildChrome();
        void DockDefaultPanels();
        Ref<UIElement> BuildViewportPanel();
        Ref<UIElement> BuildCodePanel();
        Ref<UIElement> BuildAddElementPanel();
        Ref<UIElement> BuildNavigatorPanel();
        Ref<UIElement> BuildTimelinePanel();
        Ref<UIElement> BuildPropertiesPanel();
        Ref<UIElement> BuildInteractivityPanel();
        Ref<UIElement> BuildDataPanel();
        Ref<UIElement> BuildResourcesPanel();

        void ApplyDataSet(int presetIndex);
        void AttachDocument(const Ref<UIElement>& doc);
        void InitTemplateSampleDataAndAnim(int templateIndex);
        void BindTemplateInteractions();
        void SelectHytaleSlot(int slotIndex, bool triggerAction);
        void SelectMinecraftEdition(int editionIndex);
        void SelectMinecraftSubTab(int tabIndex);
        void TransitionMinecraftHeroArt(const std::string& nextSrc, const UIColor& nextTint = { 1.0f, 1.0f, 1.0f, 1.0f });
        void SelectOmbrasCard(int cardIndex, bool animateMood);
        void SelectSettingsPage(int pageIndex);
        void SelectSettingsPreset(int presetIndex);
        void ShowPreviewToast(const std::string& msg, const UIColor& accent = { 0.216f, 0.580f, 1.0f, 1.0f });
        void PushUndoSnapshot();
        void UpdateHistoryButtons();
        void RebuildHierarchy();
        void RebuildInspector();
        void RebuildInteractivityPanel();
        void RebuildPalette();
        void RebuildDataPanel();
        void RebuildResourcesPanel(bool forceRescanAssets = false);
        void RefreshStoryboardSelector();
        void RefreshCodeView();
        void ValidateCodeLive();
        void AddWidgetToSelected(std::string_view tagName, UIElement* explicitTarget = nullptr, const UIVec2* dropLayoutPos = nullptr);
        void ReparentElement(UIElement* dragged, UIElement* target);
        void SetArtboardSize(float w, float h, const char* label);
        void UpdateZoomLabel();
        void UpdateTimelineTimeLabel();
        void SetStatus(std::string msg);

        UIContext* m_Context = nullptr;
        UIEditorOptions m_Options{};
        Ref<UIElement> m_DocRoot;
        WeakRef<UIElement> m_Selected;
        std::filesystem::path m_CurrentPath = "screen.nui";
        std::filesystem::path m_ProjectAssetRoot;
        std::filesystem::file_time_type m_WatchedWriteTime{};
        bool m_HasWatchedFile = false;
        float m_HotReloadTimer = 0.0f;
        int m_CurrentTemplate = 0;

        EditorViewMode m_ViewMode = EditorViewMode::Design;
        EditorViewMode m_PreFullscreenViewMode = EditorViewMode::Design;
        bool m_FullscreenPreview = false;
        bool m_LightTheme = false;
        UIVec2 m_ArtboardSize{ 748.0f, 492.0f };
        UIVec2 m_StagePan{ 0.0f, 0.0f };
        float m_StageZoom = 1.0f;

        // Live template interaction & smooth transition state
        bool m_LaunchAnimActive = false;
        float m_LaunchProgress = 0.0f;
        float m_PreviewToastTimer = 0.0f;
        int m_ActiveHotbarSlot = 0;
        int m_ActiveOmbrasCard = 0;
        int m_ActiveMcEdition = 1;
        int m_ActiveMcSubTab = 0;
        int m_ActiveMcVersion = 0;
        int m_ActiveSettingsPage = 0;
        int m_ActiveSettingsPreset = 3;

        // Smooth Ombras atmospheric mood crossfade
        bool m_OmbrasMoodAnimating = false;
        UIColor m_OmbrasTintCurTop{ 0.035f, 0.059f, 0.090f, 0.28f };
        UIColor m_OmbrasTintTargetTop{ 0.035f, 0.059f, 0.090f, 0.28f };
        UIColor m_OmbrasTintCurBot{ 0.027f, 0.043f, 0.063f, 0.66f };
        UIColor m_OmbrasTintTargetBot{ 0.027f, 0.043f, 0.063f, 0.66f };
        UIColor m_OmbrasBgTintCur{ 1.0f, 1.0f, 1.0f, 1.0f };
        UIColor m_OmbrasBgTintTarget{ 1.0f, 1.0f, 1.0f, 1.0f };

        // Smooth Hytale vitals animation
        bool m_VitalsAnimating = false;
        float m_HpCur = 0.86f, m_HpTarget = 0.86f;
        float m_StamCur = 0.78f, m_StamTarget = 0.78f;
        float m_ManaCur = 0.66f, m_ManaTarget = 0.66f;

        // Smooth Minecraft Launcher hero background crossfade + subtle settle zoom
        bool m_HeroFadeAnimating = false;
        float m_HeroFadeT = 1.0f;
        int m_ActiveMcBgCycle = 0;

        UIStoryboard m_Storyboard;
        std::vector<UIStoryboard> m_ExtraStoryboards;
        int m_ActiveStoryboardIdx = 0; // 0 = m_Storyboard, 1+ = m_ExtraStoryboards[idx - 1]
        UIAnimProp m_SelectedAnimProp = UIAnimProp::Opacity;
        UIEasing m_SelectedEasing = UIEasing::EaseOutCubic;
        int m_SelectedKfTrack = -1;
        int m_SelectedKfIndex = -1;
        UIDataContext m_DataContext;
        std::string m_CustomCss = ".glow {\n  border-color: #3794FF;\n  border-width: 2px;\n}\n";

        std::vector<std::string> m_UndoStack;
        std::vector<std::string> m_RedoStack;

        // DockSpace + Panels + Fullscreen Live Preview Overlay
        Ref<UIDockPanel> m_RootDock;
        Ref<UIDockPanel> m_FullscreenOverlay;
        Ref<UIScaleBox> m_FullscreenScaleBox;
        Ref<UIOverlayBox> m_FullscreenHost;
        Ref<UIDropdown> m_FullscreenTemplateDrop;
        Ref<UIDropdown> m_FullscreenScaleDrop;
        Ref<UILabel> m_FullscreenScaleBadge;
        Ref<UIElement> m_PreviewToastBox;
        Ref<UIElement> m_PreviewToastAccent;
        Ref<UILabel> m_PreviewToastLabel;
        Ref<UIStackBox> m_ActivityRail;
        Ref<UIDockSpace> m_DockSpace;
        Ref<UIElement> m_ViewportPanel;
        Ref<UIElement> m_CodePanel;
        Ref<UIElement> m_AddElementPanel;
        Ref<UIElement> m_NavigatorPanel;
        Ref<UIElement> m_TimelinePanel;
        Ref<UIElement> m_PropertiesPanel;
        Ref<UIElement> m_InteractivityPanel;
        Ref<UIElement> m_DataPanel;
        Ref<UIElement> m_ResourcesPanel;

        // Toolbar / Chrome controls
        Ref<UIDropdown> m_TemplateDrop;
        Ref<UITextInput> m_PathInput;
        Ref<StudioIconButton> m_UndoBtn;
        Ref<StudioIconButton> m_RedoBtn;
        Ref<UIButton> m_PlayBtn;
        Ref<UIButton> m_FullscreenBtn;
        Ref<UILabel> m_ZoomLabel;
        Ref<StudioIconButton> m_ThemeBtn;

        // Data & Resources dynamic containers
        int m_ActiveDataSet = 0;
        bool m_ResourcesPopulated = false;
        std::vector<Ref<UIButton>> m_DataSetBtns;
        Ref<UIStackBox> m_DataCollectionsList;
        Ref<UIStackBox> m_FontAssetsList;
        Ref<UIGridBox> m_ImageAssetsGrid;

        // Add Element & Navigator
        Ref<UIStackBox> m_PaletteList;
        std::string m_PaletteFilter;
        Ref<UITreeView> m_TreeView;
        std::unordered_map<uint64_t, WeakRef<UIElement>> m_TreeNodeMap;
        std::string m_LayerFilter;

        // Stage & Code
        Ref<UIOverlayBox> m_StageContainer;
        Ref<UIElement> m_ArtboardFrame;
        Ref<UIOverlayBox> m_DocHost;
        Ref<UIElement> m_StageInteraction;
        Ref<UITextArea> m_CodeEditor;
        Ref<UILabel> m_CodeValidationLabel;

        // Animation Timeline
        Ref<UIDropdown> m_StoryboardDrop;
        Ref<StudioIconButton> m_AnimPlayBtn;
        Ref<StudioIconButton> m_AnimLoopBtn;
        Ref<UIButton> m_AnimAutoRevBtn;
        Ref<UIDragScalar> m_AnimDurDrag;
        Ref<UILabel> m_AnimTimeLabel;
        Ref<UIElement> m_TimelineCanvas;

        // Properties, Interactivity, Data & Resources
        Ref<UIStackBox> m_InspectorList;
        Ref<UIStackBox> m_InteractivityList;
        std::string m_PropFilter;
        Ref<UIStackBox> m_DataList;
        Ref<UIStackBox> m_ThemeList;
        Ref<UIStackBox> m_PresetsList;
        Ref<UITextArea> m_CssEditor;

        // Status Bar
        Ref<UILabel> m_BreadcrumbLabel;
        Ref<UILabel> m_StatusLabel;

        static bool HasActiveAnimatedWidgets(const UIElement* el);
    };
}

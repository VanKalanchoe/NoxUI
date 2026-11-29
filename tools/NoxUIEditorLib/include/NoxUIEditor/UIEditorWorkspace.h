#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <NoxUI/NoxUI.h>
#include <NoxUIEditor/EditorIcons.h>
#include <NoxUIEditor/StudioTheme.h>

namespace NoxUI::Editor
{
    enum class EditorViewMode : uint8_t
    {
        Design = 0,
        Code,
        Play
    };

    // Embeddable Noesis Studio / Figma-grade Visual UI Editor workspace (zero SDL3 / GPU dependencies).
    class UIEditorWorkspace : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIEditorWorkspace)
        explicit UIEditorWorkspace(UIContext* context = nullptr);

        void SetContext(UIContext* context) { m_Context = context; }

        void LoadTemplate(int templateIndex);
        void NewDocument() { LoadTemplate(0); }
        bool LoadDocument(const std::filesystem::path& path);
        bool SaveDocument(const std::filesystem::path& path);
        bool CookDocument(const std::filesystem::path& nuibPath);

        const Ref<UIElement>& GetDocumentRoot() const { return m_DocRoot; }
        UIElement* GetSelected() const { return m_Selected.Lock().get(); }
        void SelectElement(UIElement* element);

        void SetViewMode(EditorViewMode mode);
        EditorViewMode GetViewMode() const { return m_ViewMode; }

        void SetLightTheme(bool light);
        bool IsLightTheme() const { return m_LightTheme; }
        void SetLeftTab(int idx);
        void SetRightTab(int idx);

        void Undo();
        void Redo();
        void DuplicateSelected();
        void DeleteSelected();

        bool OnKeyDown(const UIKeyEvent& e) override;

        std::function<void(const Ref<UITheme>&)> OnThemeChanged;

    private:
        void BuildChrome();
        void AttachDocument(const Ref<UIElement>& doc);
        void PushUndoSnapshot();
        void RebuildHierarchy();
        void RebuildInspector();
        void RebuildThemePanel();
        void RefreshCodeView();
        void AddWidgetToSelected(std::string_view tagName);
        void MoveSelected(int delta);
        void SetArtboardSize(float w, float h, const char* label);
        void SetStatus(std::string msg);

        UIContext* m_Context = nullptr;
        Ref<UIElement> m_DocRoot;
        WeakRef<UIElement> m_Selected;
        std::filesystem::path m_CurrentPath = "screen.nui";

        EditorViewMode m_ViewMode = EditorViewMode::Design;
        bool m_LightTheme = false;
        int m_LeftTab = 0;  // 0 = Layers, 1 = Insert
        int m_RightTab = 0; // 0 = Design, 1 = Theme
        UIVec2 m_ArtboardSize{ 800.0f, 520.0f };
        UIVec2 m_StagePan{ 0.0f, 0.0f };
        float m_StageZoom = 1.0f;

        std::vector<std::string> m_UndoStack;
        std::vector<std::string> m_RedoStack;

        // Top bar
        Ref<UILabel> m_BreadcrumbLabel;
        Ref<UIButton> m_DesignTabBtn;
        Ref<UIButton> m_CodeTabBtn;
        Ref<UIButton> m_PlayTabBtn;
        Ref<StudioIconButton> m_ThemeBtn;
        Ref<UITextInput> m_PathInput;

        // Left panel (Layers | Insert)
        Ref<UIButton> m_LayersTabBtn;
        Ref<UIButton> m_InsertTabBtn;
        Ref<UIElement> m_LayersPane;
        Ref<UIElement> m_InsertPane;
        Ref<UITreeView> m_TreeView;
        std::unordered_map<uint64_t, WeakRef<UIElement>> m_TreeNodeMap;
        std::string m_LayerFilter;

        // Center stage (Artboard + Code View)
        Ref<UIOverlayBox> m_CenterStack;
        Ref<UIOverlayBox> m_StageContainer;
        Ref<UIElement> m_ArtboardFrame;
        Ref<UIOverlayBox> m_DocHost;
        Ref<UIElement> m_StageInteraction;
        Ref<UIStackBox> m_CodePane;
        Ref<UITextArea> m_CodeEditor;

        // Right panel (Design | Theme)
        Ref<UIButton> m_DesignInspTabBtn;
        Ref<UIButton> m_ThemeInspTabBtn;
        Ref<UIElement> m_DesignInspPane;
        Ref<UIElement> m_ThemeInspPane;
        Ref<UIStackBox> m_InspectorList;
        Ref<UIStackBox> m_ThemeList;

        // Bottom status bar
        Ref<UILabel> m_StatusLabel;
    };
}

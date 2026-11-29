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

    // Embeddable Noesis Studio-inspired Visual UI Editor built on UIDockSpace (real movable, dockable, floatable panels).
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

        void Undo();
        void Redo();
        void DuplicateSelected();
        void DeleteSelected();

        bool OnKeyDown(const UIKeyEvent& e) override;

        std::function<void(const Ref<UITheme>&)> OnThemeChanged;

    private:
        void BuildChrome();
        Ref<UIElement> BuildViewportPanel();
        Ref<UIElement> BuildCodePanel();
        Ref<UIElement> BuildAddElementPanel();
        Ref<UIElement> BuildNavigatorPanel();
        Ref<UIElement> BuildPropertiesPanel();
        Ref<UIElement> BuildThemePanel();

        void AttachDocument(const Ref<UIElement>& doc);
        void PushUndoSnapshot();
        void RebuildHierarchy();
        void RebuildInspector();
        void RebuildPalette();
        void RebuildThemePanel();
        void RefreshCodeView();
        void AddWidgetToSelected(std::string_view tagName);
        void SetArtboardSize(float w, float h, const char* label);
        void UpdateZoomLabel();
        void SetStatus(std::string msg);

        UIContext* m_Context = nullptr;
        Ref<UIElement> m_DocRoot;
        WeakRef<UIElement> m_Selected;
        std::filesystem::path m_CurrentPath = "screen.nui";

        EditorViewMode m_ViewMode = EditorViewMode::Design;
        bool m_LightTheme = false;
        UIVec2 m_ArtboardSize{ 800.0f, 520.0f };
        UIVec2 m_StagePan{ 0.0f, 0.0f };
        float m_StageZoom = 1.0f;

        std::vector<std::string> m_UndoStack;
        std::vector<std::string> m_RedoStack;

        // DockSpace + Panel references
        Ref<UIDockSpace> m_DockSpace;
        Ref<UIElement> m_ViewportPanel;
        Ref<UIElement> m_CodePanel;
        Ref<UIElement> m_AddElementPanel;
        Ref<UIElement> m_NavigatorPanel;
        Ref<UIElement> m_PropertiesPanel;
        Ref<UIElement> m_ThemePanel;

        // Toolbar / Chrome controls
        Ref<UITextInput> m_PathInput;
        Ref<UIButton> m_PlayBtn;
        Ref<UILabel> m_ZoomLabel;
        Ref<StudioIconButton> m_ThemeBtn;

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

        // Properties & Theme
        Ref<UIStackBox> m_InspectorList;
        std::string m_PropFilter;
        Ref<UIStackBox> m_ThemeList;

        // Status Bar
        Ref<UILabel> m_BreadcrumbLabel;
        Ref<UILabel> m_StatusLabel;
    };
}

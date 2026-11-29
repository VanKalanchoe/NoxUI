#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <NoxUI/NoxUI.h>

namespace NoxUI::Editor
{
    // Embeddable Noesis Studio / Figma-style Visual UI Editor workspace (zero SDL3 / GPU dependencies).
    // Hosts a pan/zoom artboard stage with 8-point resize handles, categorized widget palette,
    // clean container-only hierarchy tree, rich categorized Property Inspector (dropdowns, drag scalars,
    // color pickers, class chips), and Undo/Redo.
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

        void SetDesignMode(bool designMode);
        bool IsDesignMode() const { return m_DesignMode; }

        void SetLightTheme(bool light);
        bool IsLightTheme() const { return m_LightTheme; }

        void Undo();
        void Redo();
        void DuplicateSelected();
        void DeleteSelected();

        bool OnKeyDown(const UIKeyEvent& e) override;

        // Optional callback fired when user toggles Light/Dark theme so host can swap UIContext::SetTheme.
        std::function<void(const Ref<UITheme>&)> OnThemeChanged;

    private:
        void BuildChrome();
        void AttachDocument(const Ref<UIElement>& doc);
        void PushUndoSnapshot();
        void RebuildHierarchy();
        void RebuildInspector();
        void AddWidgetToSelected(std::string_view tagName);
        void MoveSelected(int delta);
        void SetArtboardSize(float w, float h, const char* label);
        void SetStatus(std::string msg);

        UIContext* m_Context = nullptr;
        Ref<UIElement> m_DocRoot;
        WeakRef<UIElement> m_Selected;
        std::filesystem::path m_CurrentPath = "screen.nui";

        bool m_DesignMode = true;
        bool m_LightTheme = false;
        UIVec2 m_ArtboardSize{ 800.0f, 520.0f };
        UIVec2 m_StagePan{ 0.0f, 0.0f };
        float m_StageZoom = 1.0f;

        std::vector<std::string> m_UndoStack;
        std::vector<std::string> m_RedoStack;

        // Editor chrome sub-panels
        Ref<UIStackBox> m_HierarchyList;
        Ref<UIStackBox> m_InspectorList;
        Ref<UIOverlayBox> m_StageContainer;
        Ref<UIElement> m_ArtboardFrame;
        Ref<UIOverlayBox> m_DocHost;
        Ref<UIElement> m_StageInteraction;
        Ref<UILabel> m_StatusLabel;
        Ref<UIButton> m_ModeBtn;
        Ref<UIButton> m_ThemeBtn;
        Ref<UITextInput> m_PathInput;
    };
}

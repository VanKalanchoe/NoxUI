#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include <NoxUI/NoxUI.h>

namespace NoxUI::Editor
{
    // Embeddable visual UI Editor workspace (zero SDL3 / GPU dependencies).
    // Can be hosted standalone in NoxUIEditor.exe or docked directly inside NoxEditor.
    class UIEditorWorkspace : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIEditorWorkspace)
        UIEditorWorkspace();

        void NewDocument();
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

        // Optional callback fired when user toggles Light/Dark theme so host can swap UIContext::SetTheme.
        std::function<void(const Ref<UITheme>&)> OnThemeChanged;

    private:
        void BuildChrome();
        void RebuildHierarchy();
        void RebuildInspector();
        void AddWidgetToSelected(std::string_view tagName);
        void DeleteSelected();
        void MoveSelected(int delta);
        void SetStatus(std::string msg);

        Ref<UIElement> m_DocRoot;
        WeakRef<UIElement> m_Selected;
        std::filesystem::path m_CurrentPath = "untitled.nui";

        bool m_DesignMode = true;
        bool m_LightTheme = false;
        UIVec2 m_CanvasPreset{ 0.0f, 0.0f }; // {0, 0} = fill available canvas

        // Editor chrome sub-panels
        Ref<UIStackBox> m_HierarchyList;
        Ref<UIStackBox> m_InspectorList;
        Ref<UIOverlayBox> m_CanvasHost;
        Ref<UIElement> m_CanvasFrame;
        Ref<UIInspectorOverlay> m_GizmoOverlay;
        Ref<UILabel> m_StatusLabel;
        Ref<UIButton> m_ModeBtn;
        Ref<UIButton> m_ThemeBtn;
        Ref<UITextInput> m_PathInput;
    };
}

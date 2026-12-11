#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Rendering/UIDrawList.h"

namespace NoxUI
{
    // A small button that shows only an icon: a toolbar's Play or Move tool, a card's "...", a chevron that opens a section.
    // The icon is an SVG icon (SvgIcon, "<set>:<icon>" of UISvgIcons, inset by Padding), a texture (Texture, inset by Padding) or
    // drawn by DrawIcon -- the SVG icon and DrawIcon in the colour the button's state gives.
    //
    // Look: nothing at rest; hovered or pressed, a soft fill; Active (a mode that is on: the Move tool, Play while playing) an
    // accent fill with an accent border (ActiveLook::Fill) or only the soft fill with the icon in the accent colour
    // (ActiveLook::Tint, a chevron that is open). Icon colours: Active "Accent" (Fill: a light accent), hovered "Text", at rest
    // "TextMuted" (theme tokens).
    //
    // Toggle: a click flips Active first and calls OnToggled. OnClickAt gets the button's bounds (a menu that opens under it).
    class UIIconButton : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIIconButton)
        using IconPainter = std::function<void(UIDrawList& drawList, const UIRect& bounds, const UIColor& color)>;
        enum class ActiveLook : uint8_t { Fill, Tint };

        explicit UIIconButton(IconPainter icon = {}, std::string tooltip = {}, std::function<void()> onClick = {});
        // A texture as the icon (a backend texture).
        static Ref<UIIconButton> FromTexture(UITextureID texture, std::string tooltip = {}, std::function<void()> onClick = {});
        // An SVG icon of a registered icon set ("lucide:play") as the icon.
        static Ref<UIIconButton> FromSvg(std::string svgIcon, std::string tooltip = {}, std::function<void()> onClick = {});

        IconPainter DrawIcon;
        UITextureID Texture = kInvalidTextureID;
        std::string SvgIcon;
        float SvgStrokeWidth = 0.0f; // (icon units; 0: the file's own)
        bool Active = false;
        bool Toggle = false;
        ActiveLook ActiveStyle = ActiveLook::Fill;
        float CornerRadius = 4.0f;

        std::function<void()> OnClick;
        std::function<void(bool active)> OnToggled;
        std::function<void(const UIRect& bounds)> OnClickAt;

        bool OnPointerUp(const UIPointerEvent& e) override;
        bool OnKeyDown(const UIKeyEvent& e) override;

        // The colour the icon is drawn in now (DrawIcon gets it).
        UIColor IconColor(const UITheme& theme) const;

    protected:
        UIVec2 ComputeDesiredSize() override { return FixedSize; }
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        void Activate();
        mutable UIPaintMemo m_PaintMemo; // (HashPaintOutput: what it painted last for the fingerprint)
    };
}

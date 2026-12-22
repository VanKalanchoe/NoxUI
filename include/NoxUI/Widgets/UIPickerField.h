#pragma once

#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // A field that shows what is picked -- an asset, a file, a colour -- and opens a picker when clicked (the application's list,
    // a colour picker). At its left a small tile with the thing's picture, its colour or its type's icon; then its name (a long one
    // loses its middle); a chevron at the right. Nothing picked: the tile empty and Placeholder in the faint text colour.
    // Theme class Dropdown (so it is the field of where it sits: "inset" in a card, "panel" in a panel); metrics on it: tile_size
    // (20), tile_radius (5), tile_gap (8), min_text (4: the least room for the name, in font sizes); tokens PickerTile (the tile
    // under an icon), TextMuted (the icon), TextFaint (the placeholder).
    class UIPickerField : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIPickerField)
        explicit UIPickerField(std::string text = {}, std::function<void(const UIRect& bounds)> onOpen = {});

        std::string Text;                        // the picked thing's name; empty: nothing picked
        std::string Placeholder = "None";        // shown when Text is empty
        std::string Icon;                        // "<set>:<icon>" on the tile (the picked thing's type)
        UITextureID Picture = kInvalidTextureID; // a picture on the tile instead (a thumbnail)
        UIVec2 PictureUV0{ 0.0f, 0.0f };          // the part of Picture shown on the square tile (crop a wide picture,
        UIVec2 PictureUV1{ 1.0f, 1.0f };          // flip one stored bottom row first)
        UIColor Swatch{ 0.0f, 0.0f, 0.0f, 0.0f }; // a colour on the tile instead (alpha 0: none)
        bool ShowTile = true;
        bool ShowChevron = true;

        // Called on a click with the field's bounds (open the picker under it).
        std::function<void(const UIRect& bounds)> OnOpen;
        std::function<void(const UIRect& bounds)> OnContextMenu;

        bool OnPointerUp(const UIPointerEvent& e) override;
        // The tile, the chevron and a few letters of the name (metric min_text: that many times the font size, default 4).
        float MinimumWidth() override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        float TileSize() const;
        float TileGap() const;
    };
}

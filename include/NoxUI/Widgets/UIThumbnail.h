#pragma once

#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    // A square picture of a thing -- an asset's rendered thumbnail, a texture, a colour -- or, without one, its type's icon in the
    // middle (an asset field's picture, as Unreal's details panel shows beside an asset slot). Theme class Thumbnail: its size
    // (width / height), fill (the empty square), corner radius, edge per state; tokens TextMuted (the icon), TextFaint (the icon
    // when Empty). A double click calls OnActivate (open the asset), a single click OnClick.
    class UIThumbnail : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIThumbnail)
        UIThumbnail();

        UITextureID Picture = kInvalidTextureID; // the picture; kInvalidTextureID: the icon
        UIVec2 PictureUV0{ 0.0f, 0.0f };          // the part of the picture shown (crop to a square, flip one stored bottom row
        UIVec2 PictureUV1{ 1.0f, 1.0f };          // first)
        UIColor Swatch{ 0.0f, 0.0f, 0.0f, 0.0f }; // a colour instead (alpha 0: none)
        std::string Icon;                        // "<set>:<icon>" when there is no picture
        bool Empty = false;                      // nothing picked: the icon faint

        std::function<void()> OnClick;
        std::function<void()> OnActivate;

        bool OnPointerUp(const UIPointerEvent& e) override;

    protected:
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        uint64_t m_LastClickMs = 0;
    };
}

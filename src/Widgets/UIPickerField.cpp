#include "NoxUI/Widgets/UIPickerField.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UITheme.h"
#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UIIcons.h"
#include "NoxUI/Rendering/UISvgIcons.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    namespace
    {
        constexpr float kChevronRoom = 18.0f; // the chevron and its space before the text (as UIDropdown)

        Ref<UIFont> StyleFont(const UIElement& element)
        {
            const std::string& name = element.GetFontName();
            return name.empty() ? nullptr : UIFont::GetFont(name);
        }
    }

    UIPickerField::UIPickerField(std::string text, std::function<void(const UIRect&)> onOpen)
        : Text(std::move(text)), OnOpen(std::move(onOpen))
    {
        StyleClass = "Dropdown";
        DrawBackground = true;
        PaddingFromStyle = true;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;
        WidthMode = UISizeMode::Fill;
    }

    float UIPickerField::TileSize() const
    {
        return ShowTile ? GetStyle().Metric("tile_size", 20.0f) : 0.0f;
    }

    float UIPickerField::TileGap() const
    {
        return ShowTile ? GetStyle().Metric("tile_gap", 8.0f) : 0.0f;
    }

    bool UIPickerField::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == UIMouseButton::Right && IsEnabled() && OnContextMenu && GetBounds().Contains(e.Position))
        {
            auto open = OnContextMenu;
            open(GetBounds());
            return true;
        }
        if (e.Button != 1 || !IsEnabled())
            return false;
        if (GetBounds().Contains(e.Position) && OnOpen)
        {
            auto onOpen = OnOpen; // (the picker may rebuild the panel this field is in)
            onOpen(GetBounds());
        }
        return true;
    }

    UIVec2 UIPickerField::ComputeDesiredSize()
    {
        const UIStyleBox& style = GetStyle();
        const std::string& shown = Text.empty() ? Placeholder : Text;
        const UIVec2 text = UILabel::MeasureText(shown, StyleFont(*this), style.FontSize);
        // (a long name gives way first: two letters' room at least)
        const float textWidth = std::min(text.x, style.FontSize * 6.0f);
        return { Padding.Horizontal() + TileSize() + TileGap() + textWidth + (ShowChevron ? kChevronRoom : 0.0f),
                 std::max(TileSize(), text.y) + Padding.Vertical() };
    }

    float UIPickerField::MinimumWidth()
    {
        const UIStyleBox& style = GetStyle();
        const std::string& shown = Text.empty() ? Placeholder : Text;
        const float text = std::min(UILabel::MeasureText(shown, StyleFont(*this), style.FontSize).x, style.FontSize * style.Metric("min_text", 4.0f));
        return std::max(LayoutMinSize().x, Padding.Horizontal() + TileSize() + TileGap() + text + (ShowChevron ? kChevronRoom : 0.0f));
    }

    void UIPickerField::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
        const UIStyleBox& style = GetStyle();
        const UIRect& b = GetBounds();
        const float cy = (b.Min.y + b.Max.y) * 0.5f;
        float x = b.Min.x + Padding.Left;

        if (const float tile = TileSize(); tile > 0.0f)
        {
            const glm::vec2 min{ x, std::round(cy - tile * 0.5f) };
            const glm::vec2 max{ x + tile, min.y + tile };
            const glm::vec4 radius(style.Metric("tile_radius", 5.0f));
            if (Picture != kInvalidTextureID && !Text.empty())
            {
                drawList.AddTexturedQuad(min, max, Picture, PictureUV0, PictureUV1, glm::vec4(1.0f), radius);
            }
            else if (Swatch.a > 0.0f)
            {
                drawList.AddRoundedRect(min, max, { Swatch.r, Swatch.g, Swatch.b, 1.0f }, radius);
            }
            else
            {
                drawList.AddRoundedRect(min, max, theme.GetToken("PickerTile", theme.GetToken("Surface2", { 0.16f, 0.17f, 0.2f, 1.0f })), radius);
                if (!Icon.empty() && !Text.empty())
                {
                    const float inset = std::round(tile * 0.2f);
                    UISvgIcons::Get().Draw(drawList, Icon, min + glm::vec2(inset), max - glm::vec2(inset), theme.GetToken("TextMuted", style.TextColor));
                }
            }
            x = max.x + TileGap();
        }

        const float right = b.Max.x - Padding.Right - (ShowChevron ? kChevronRoom : 0.0f);
        const Ref<UIFont> font = StyleFont(*this);
        const std::string shown = UILabel::ElideText(Text.empty() ? Placeholder : Text, font, style.FontSize, std::max(0.0f, right - x),
                                                     UITextElide::Middle);
        const UIVec2 size = UILabel::MeasureText(shown, font, style.FontSize);
        const UIColor textColor = Text.empty() ? theme.GetToken("TextFaint", style.TextColor) : style.TextColor;
        drawList.AddText(shown, font, { x, cy - size.y * 0.5f }, style.FontSize, textColor);

        if (ShowChevron)
            Icons::DrawChevron(drawList, { b.Max.x - Padding.Right - 6.0f, cy }, 7.0f, true, theme.GetToken("TextMuted", style.TextColor), 1.5f);
    }

    void UIPickerField::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Text, Placeholder, Icon, Picture, PictureUV0, PictureUV1, Swatch, ShowTile, ShowChevron);
    }
}

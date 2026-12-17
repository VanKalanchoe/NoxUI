#pragma once

#include <functional>
#include <string>
#include <vector>

#include "NoxUI/Layout/UILayout.h"

namespace NoxUI
{
    class UIDrawList;
    class UITheme;

    // Pick one of a few options, each shown in full instead of hidden in a drop-down: a list of rows (UIOptionList, a project's
    // start scene) or a row of picture cards (UIPictureChoice, a window mode). A click picks; the picked one is the style's "on"
    // variant. Everything about the look is in the theme.

    // Rows one under the other: a picture tile with an icon, the option's title and a muted line under it, a radio at the right.
    // Theme classes: ChoiceList (gap between rows), ChoiceRow (a row: fill per state, padding, height; "on" the picked one),
    // ChoiceThumb (the icon's tile: width, height, fill); tokens Radio (the ring of a radio not picked) and Accent (the picked one).
    class UIOptionList : public UIStackBox
    {
    public:
        NOXUI_STATE_HASH(UIOptionList)

        struct Option
        {
            std::string Title;
            std::string Detail;  // the muted line (a path, what the option means); empty: none
            std::string Icon;    // "<set>:<icon>" drawn in the tile; empty: no tile
            std::string Tooltip;
        };

        explicit UIOptionList(std::vector<Option> options = {}, int selectedIndex = -1, std::function<void(int)> onSelectionChanged = {});

        void SetOptions(std::vector<Option> options);
        const std::vector<Option>& GetOptions() const { return m_Options; }
        // Below 0: none picked.
        void SetSelectedIndex(int index, bool notify = false);
        int GetSelectedIndex() const { return m_SelectedIndex; }

        std::function<void(int)> OnSelectionChanged;

    private:
        void Rebuild();

        std::vector<Option> m_Options;
        int m_SelectedIndex = -1;
    };

    // Cards side by side, each a picture over a title and a muted line, as wide as each other; narrower than the theme's
    // stack_below the cards go one under the other. The picture is drawn by the application (Paint) inside a well.
    // Theme classes: PictureChoice (gap, metrics stack_below), ChoiceCard (a card: fill, edge, padding per state; "on" the
    // picked one), ChoicePicture (the picture's well: height, fill, corner radius).
    class UIPictureChoice : public UIStackBox
    {
    public:
        NOXUI_STATE_HASH(UIPictureChoice)

        // Draws an option's picture into `rect` (the well, inside its corners); `picked` while it is the picked option.
        using Painter = std::function<void(UIDrawList& drawList, const UIRect& rect, const UITheme& theme, bool picked)>;

        struct Option
        {
            std::string Title;
            std::string Detail;
            Painter Paint;
            std::string Tooltip;
        };

        explicit UIPictureChoice(std::vector<Option> options = {}, int selectedIndex = -1, std::function<void(int)> onSelectionChanged = {});

        void SetOptions(std::vector<Option> options);
        void SetSelectedIndex(int index, bool notify = false);
        int GetSelectedIndex() const { return m_SelectedIndex; }

        std::function<void(int)> OnSelectionChanged;

    private:
        void Rebuild();

        std::vector<Option> m_Options;
        int m_SelectedIndex = -1;
    };
}

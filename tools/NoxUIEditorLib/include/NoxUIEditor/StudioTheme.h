#pragma once

#include <NoxUI/NoxUI.h>

namespace NoxUI::Editor
{
    // High-density Figma / Noesis Studio-grade Dark theme (12.5px body, 24px compact controls, 4-tier surfaces, 1px hairlines).
    inline Ref<UITheme> CreateStudioTheme(bool light = false)
    {
        Ref<UITheme> theme = light ? UITheme::CreateLight() : UITheme::CreateDefault();

        if (!light)
        {
            theme->SetToken("Background",  { 0.047f, 0.055f, 0.075f, 1.0f }); // #0C0E13 stage
            theme->SetToken("Surface0",    { 0.075f, 0.086f, 0.118f, 1.0f }); // #13161E panels
            theme->SetToken("Surface1",    { 0.106f, 0.122f, 0.165f, 1.0f }); // #1B1F2A controls
            theme->SetToken("Surface2",    { 0.141f, 0.165f, 0.220f, 1.0f }); // #242A38 hover
            theme->SetToken("Border",      { 0.149f, 0.173f, 0.227f, 1.0f }); // #262C3A hairline
            theme->SetToken("Accent",      { 0.231f, 0.510f, 0.965f, 1.0f }); // #3B82F6 blue
            theme->SetToken("AccentHover", { 0.325f, 0.580f, 0.980f, 1.0f });
            theme->SetToken("Text",        { 0.902f, 0.918f, 0.949f, 1.0f }); // #E6EAF2
            theme->SetToken("TextMuted",   { 0.518f, 0.565f, 0.647f, 1.0f }); // #8490A5
        }

        const UIColor bg      = theme->GetToken("Background");
        const UIColor surf0   = theme->GetToken("Surface0");
        const UIColor surf1   = theme->GetToken("Surface1");
        const UIColor surf2   = theme->GetToken("Surface2");
        const UIColor border  = theme->GetToken("Border");
        const UIColor accent  = theme->GetToken("Accent");
        const UIColor accentH = theme->GetToken("AccentHover");
        const UIColor text    = theme->GetToken("Text");
        const UIColor muted   = theme->GetToken("TextMuted");

        auto makeBox = [&](UIColor fill, UIColor brd, float brdT, float rad, UIThickness pad, UIColor txt, float fs)
        {
            UIStyleBox s{};
            s.FillColor = fill;
            s.FillColorBottom = fill;
            s.BorderColor = brd;
            s.BorderThickness = brdT;
            s.CornerRadius = UICornerRadius::All(rad);
            s.Padding = pad;
            s.TextColor = txt;
            s.FontSize = fs;
            s.TransitionSeconds = 0.06f;
            return s;
        };

        theme->SetStyle("Background", makeBox(bg, border, 0.0f, 0.0f, UIThickness::All(0.0f), text, 13.0f));
        theme->SetStyle("Surface",    makeBox(surf0, border, 0.0f, 0.0f, UIThickness::All(0.0f), text, 13.0f));
        theme->SetStyle("Panel",      makeBox(surf0, border, 1.0f, 0.0f, UIThickness::All(0.0f), text, 13.0f));
        theme->SetStyle("TopBar",     makeBox(surf0, border, 1.0f, 0.0f, UIThickness::Symmetric(10.0f, 5.0f), text, 13.0f));
        theme->SetStyle("Label",      makeBox({ 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0.0f, 0.0f, UIThickness::All(0.0f), text, 13.0f));

        theme->SetStyle("Button",          makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(9.0f, 4.0f), text, 12.5f));
        theme->SetStyle("Button:hover",    makeBox(surf2, accent, 1.0f, 4.0f, UIThickness::Symmetric(9.0f, 4.0f), text, 12.5f));
        theme->SetStyle("Button:pressed",  makeBox({ accent.r, accent.g, accent.b, 0.35f }, accentH, 1.0f, 4.0f, UIThickness::Symmetric(9.0f, 4.0f), text, 12.5f));
        theme->SetStyle("Button.primary",  makeBox(accent, accentH, 1.0f, 4.0f, UIThickness::Symmetric(9.0f, 4.0f), { 1, 1, 1, 1 }, 12.5f));
        theme->SetStyle("Button.primary:hover", makeBox(accentH, accent, 1.0f, 4.0f, UIThickness::Symmetric(9.0f, 4.0f), { 1, 1, 1, 1 }, 12.5f));

        theme->SetStyle("TextInput",       makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(7.0f, 4.0f), text, 12.5f));
        theme->SetStyle("TextInput:hover", makeBox(surf1, accent, 1.0f, 4.0f, UIThickness::Symmetric(7.0f, 4.0f), text, 12.5f));
        theme->SetStyle("TextInput:focus", makeBox(surf1, accentH, 1.5f, 4.0f, UIThickness::Symmetric(7.0f, 4.0f), text, 12.5f));

        theme->SetStyle("DragScalar",       makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(6.0f, 3.0f), text, 12.5f));
        theme->SetStyle("DragScalar:hover", makeBox(surf2, accent, 1.0f, 4.0f, UIThickness::Symmetric(6.0f, 3.0f), text, 12.5f));
        theme->SetStyle("DragScalar:focus", makeBox(surf1, accentH, 1.5f, 4.0f, UIThickness::Symmetric(6.0f, 3.0f), text, 12.5f));

        theme->SetStyle("CheckBox",   makeBox(surf1, border, 1.0f, 3.0f, UIThickness::All(0.0f), text, 12.5f));
        theme->SetStyle("Slider",     makeBox(surf1, border, 1.0f, 3.0f, UIThickness::All(0.0f), muted, 12.5f));
        theme->SetStyle("TreeView",   makeBox({ 0, 0, 0, 0 }, border, 0.0f, 0.0f, UIThickness::All(0.0f), text, 12.5f));
        theme->SetStyle("TreeRow",    makeBox({ 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0.0f, 4.0f, UIThickness::Symmetric(8.0f, 4.0f), text, 11.5f));
        theme->SetStyle("TreeRow:hover", makeBox(surf1, { 0, 0, 0, 0 }, 0.0f, 4.0f, UIThickness::Symmetric(8.0f, 4.0f), text, 11.5f));
        theme->SetStyle("Dropdown",   makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(7.0f, 3.0f), text, 12.5f));
        theme->SetStyle("Dropdown:hover", makeBox(surf2, accent, 1.0f, 4.0f, UIThickness::Symmetric(7.0f, 3.0f), text, 12.5f));
        theme->SetStyle("Badge",      makeBox({ accent.r, accent.g, accent.b, 0.18f }, accent, 1.0f, 10.0f, UIThickness::Symmetric(7.0f, 2.0f), text, 11.0f));
        theme->SetStyle("ColorEdit",  makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(6.0f, 3.0f), text, 12.0f));
        theme->SetStyle("Tooltip",    makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(8.0f, 5.0f), text, 12.0f));
        theme->SetStyle("MenuPopup",  makeBox(surf0, border, 1.0f, 6.0f, UIThickness::All(4.0f), text, 12.5f));

        UIStylePatch compact{};
        compact.Padding = UIThickness::Symmetric(7.0f, 3.0f);
        compact.FontSize = 12.0f;
        theme->SetRule(".compact", compact);

        return theme;
    }
}

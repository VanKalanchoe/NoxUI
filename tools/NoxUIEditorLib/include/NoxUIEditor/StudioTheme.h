#pragma once

#include <NoxUI/NoxUI.h>

namespace NoxUI::Editor
{
    // Noesis Studio-inspired neutral graphite theme:
    // high-contrast readable typography (13.5px), recessed dark inputs, full-width section headers, and crisp 1px hairlines.
    inline Ref<UITheme> CreateStudioTheme(bool light = false)
    {
        Ref<UITheme> theme = light ? UITheme::CreateLight() : UITheme::CreateDefault();

        if (!light)
        {
            theme->SetToken("Background",  { 0.094f, 0.094f, 0.102f, 1.0f }); // #18181A stage / outer
            theme->SetToken("Surface0",    { 0.125f, 0.125f, 0.133f, 1.0f }); // #202022 panels
            theme->SetToken("Surface1",    { 0.169f, 0.169f, 0.180f, 1.0f }); // #2B2B2E headers / tabs / toolbar
            theme->SetToken("Surface2",    { 0.216f, 0.216f, 0.231f, 1.0f }); // #37373B hover
            theme->SetToken("InputBg",     { 0.078f, 0.078f, 0.086f, 1.0f }); // #141416 recessed inputs
            theme->SetToken("Border",      { 0.220f, 0.220f, 0.239f, 1.0f }); // #38383D 1px hairline
            theme->SetToken("Accent",      { 0.216f, 0.580f, 1.000f, 1.0f }); // #3794FF Noesis blue
            theme->SetToken("AccentHover", { 0.320f, 0.650f, 1.000f, 1.0f });
            theme->SetToken("Text",        { 0.918f, 0.918f, 0.937f, 1.0f }); // #EAEAEF high-contrast text
            theme->SetToken("TextMuted",   { 0.650f, 0.650f, 0.690f, 1.0f }); // #A6A6B0 clearly readable muted text
        }
        else
        {
            theme->SetToken("InputBg",     { 1.000f, 1.000f, 1.000f, 1.0f });
        }

        const UIColor bg      = theme->GetToken("Background");
        const UIColor surf0   = theme->GetToken("Surface0");
        const UIColor surf1   = theme->GetToken("Surface1");
        const UIColor surf2   = theme->GetToken("Surface2");
        const UIColor inputBg = theme->GetToken("InputBg", surf0);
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
            s.TransitionSeconds = 0.05f;
            return s;
        };

        theme->SetStyle("Background",  makeBox(bg, border, 0.0f, 0.0f, UIThickness::All(0.0f), text, 17.5f));
        theme->SetStyle("Surface",     makeBox(surf0, border, 0.0f, 0.0f, UIThickness::All(0.0f), text, 17.5f));
        theme->SetStyle("Panel",       makeBox(surf0, border, 1.0f, 0.0f, UIThickness::All(0.0f), text, 17.5f));
        theme->SetStyle("TopBar",      makeBox(surf1, border, 1.0f, 0.0f, UIThickness::Symmetric(8.0f, 4.0f), text, 17.0f));
        theme->SetStyle("Label",       makeBox({ 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0.0f, 0.0f, UIThickness::All(0.0f), text, 17.5f));

        // Clean, crisp studio buttons
        theme->SetStyle("Button",              makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(10.0f, 5.0f), text, 16.5f));
        theme->SetStyle("Button:hover",        makeBox(surf2, accent, 1.0f, 4.0f, UIThickness::Symmetric(10.0f, 5.0f), text, 16.5f));
        theme->SetStyle("Button:pressed",      makeBox({ accent.r, accent.g, accent.b, 0.30f }, accentH, 1.0f, 4.0f, UIThickness::Symmetric(10.0f, 5.0f), text, 16.5f));
        theme->SetStyle("Button.primary",      makeBox(accent, accentH, 1.0f, 4.0f, UIThickness::Symmetric(10.0f, 5.0f), { 1, 1, 1, 1 }, 16.5f));
        theme->SetStyle("Button.primary:hover",makeBox(accentH, accent, 1.0f, 4.0f, UIThickness::Symmetric(10.0f, 5.0f), { 1, 1, 1, 1 }, 16.5f));

        // Recessed high-contrast inputs (like Noesis Studio)
        theme->SetStyle("TextInput",       makeBox(inputBg, border, 1.0f, 3.0f, UIThickness::Symmetric(8.0f, 5.0f), text, 16.5f));
        theme->SetStyle("TextInput:hover", makeBox(inputBg, accent, 1.0f, 3.0f, UIThickness::Symmetric(8.0f, 5.0f), text, 16.5f));
        theme->SetStyle("TextInput:focus", makeBox(inputBg, accentH, 1.5f, 3.0f, UIThickness::Symmetric(8.0f, 5.0f), text, 16.5f));

        theme->SetStyle("DragScalar",       makeBox(inputBg, border, 1.0f, 3.0f, UIThickness::Symmetric(7.0f, 4.0f), text, 16.0f));
        theme->SetStyle("DragScalar:hover", makeBox(surf1, accent, 1.0f, 3.0f, UIThickness::Symmetric(7.0f, 4.0f), text, 16.0f));
        theme->SetStyle("DragScalar:focus", makeBox(inputBg, accentH, 1.5f, 3.0f, UIThickness::Symmetric(7.0f, 4.0f), text, 16.0f));

        theme->SetStyle("Dropdown",       makeBox(inputBg, border, 1.0f, 3.0f, UIThickness::Symmetric(8.0f, 4.0f), text, 16.5f));
        theme->SetStyle("Dropdown:hover", makeBox(surf1, accent, 1.0f, 3.0f, UIThickness::Symmetric(8.0f, 4.0f), text, 16.5f));

        theme->SetStyle("CheckBox",   makeBox(inputBg, border, 1.0f, 3.0f, UIThickness::All(0.0f), text, 16.5f));
        theme->SetStyle("Slider",     makeBox(inputBg, border, 1.0f, 3.0f, UIThickness::All(0.0f), muted, 16.0f));
        theme->SetStyle("TreeView",   makeBox({ 0, 0, 0, 0 }, border, 0.0f, 0.0f, UIThickness::All(0.0f), text, 17.5f));

        // Full-width Noesis-style collapsible section bars
        theme->SetStyle("TreeRow",       makeBox(surf1, border, 0.0f, 3.0f, UIThickness::Symmetric(8.0f, 5.0f), text, 16.5f));
        theme->SetStyle("TreeRow:hover", makeBox(surf2, border, 0.0f, 3.0f, UIThickness::Symmetric(8.0f, 5.0f), text, 16.5f));

        // DockSpace tabs & floating windows
        theme->SetStyle("TabPanel",   makeBox(surf0, border, 1.0f, 0.0f, UIThickness::All(0.0f), text, 16.5f));
        theme->SetStyle("TabBar",     makeBox(bg, border, 0.0f, 0.0f, UIThickness::Symmetric(4.0f, 2.0f), muted, 16.5f));
        theme->SetStyle("Tab",        makeBox(bg, border, 0.0f, 3.0f, UIThickness::Symmetric(10.0f, 5.0f), muted, 16.5f));
        theme->SetStyle("Tab:hover",  makeBox(surf1, border, 0.0f, 3.0f, UIThickness::Symmetric(10.0f, 5.0f), text, 16.5f));
        theme->SetStyle("Tab.active", makeBox(surf1, accent, 1.0f, 3.0f, UIThickness::Symmetric(10.0f, 5.0f), text, 16.5f));
        theme->SetStyle("Tab.active:hover", makeBox(surf2, accent, 1.0f, 3.0f, UIThickness::Symmetric(10.0f, 5.0f), text, 16.5f));
        theme->SetStyle("Window",     makeBox(surf0, border, 1.0f, 6.0f, UIThickness::All(0.0f), text, 16.5f));
        theme->SetStyle("WindowTitleBar", makeBox(surf1, border, 1.0f, 6.0f, UIThickness::Symmetric(10.0f, 6.0f), text, 16.5f));

        theme->SetStyle("Badge",      makeBox({ accent.r, accent.g, accent.b, 0.20f }, accent, 1.0f, 10.0f, UIThickness::Symmetric(8.0f, 2.0f), text, 15.0f));
        theme->SetStyle("ColorEdit",  makeBox(inputBg, border, 1.0f, 3.0f, UIThickness::Symmetric(6.0f, 4.0f), text, 15.5f));
        theme->SetStyle("Tooltip",    makeBox(surf1, border, 1.0f, 4.0f, UIThickness::Symmetric(9.0f, 6.0f), text, 15.5f));
        theme->SetStyle("MenuPopup",  makeBox(surf0, border, 1.0f, 6.0f, UIThickness::All(4.0f), text, 16.5f));

        UIStylePatch compact{};
        compact.Padding = UIThickness::Symmetric(8.0f, 4.0f);
        compact.FontSize = 15.5f;
        theme->SetRule(".compact", compact);

        return theme;
    }
}

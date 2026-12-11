#include "NoxUI/Widgets/UIIcon.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UISvgIcons.h"

namespace NoxUI
{
    namespace
    {
        std::string LowerAscii(std::string_view sv)
        {
            std::string out;
            out.reserve(sv.size());
            for (char c : sv)
                out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            return out;
        }

        void Line(UIDrawList& dl, const UIVec2& a, const UIVec2& b, float t, const UIColor& c)
        {
            dl.AddBezier(a, a + (b - a) * 0.33f, a + (b - a) * 0.66f, b, t, c);
        }

        void Dot(UIDrawList& dl, const UIVec2& c, float r, const UIColor& col)
        {
            dl.AddRoundedRect({ c.x - r, c.y - r }, { c.x + r, c.y + r }, col, glm::vec4(r));
        }

        UIColor Brighten(const UIColor& c, float amt)
        {
            return {
                std::min(1.0f, c.r + (1.0f - c.r) * amt),
                std::min(1.0f, c.g + (1.0f - c.g) * amt),
                std::min(1.0f, c.b + (1.0f - c.b) * amt),
                c.a
            };
        }

        UIColor Darken(const UIColor& c, float factor)
        {
            return { c.r * factor, c.g * factor, c.b * factor, c.a };
        }
    }

    UIIcon::UIIcon(std::string glyph, float size)
        : Glyph(std::move(glyph)), Size(size)
    {
        StyleClass = "Label";
        DrawBackground = false;
        HitTestMode = UIHitTestMode::PassThrough;
    }

    UIVec2 UIIcon::ComputeDesiredSize()
    {
        const float s = std::max(8.0f, Size);
        return { s + Padding.Horizontal(), s + Padding.Vertical() };
    }

    void UIIcon::OnPaint(UIDrawList& dl, const UITheme& theme)
    {
        UIElement::OnPaint(dl, theme);

        const UIStyleBox& style = GetResolvedStyle();
        const UIColor col = UseCustomColor ? Color : style.TextColor;
        const UIColor hi  = UseSecondaryColor ? SecondaryColor : Brighten(col, 0.42f);
        const UIColor lo  = Darken(col, 0.58f);

        const UIRect inner = GetBounds().Inset(Padding);
        if (Glyph.find(':') != std::string::npos)
        {
            UISvgIcons::Get().Draw(dl, Glyph, inner.Min, inner.Max, col, StrokeWidth);
            return;
        }
        const float s = std::max(8.0f, std::min(inner.Width(), inner.Height()));
        const UIVec2 c = inner.Center();
        const float r = s * 0.44f;
        const float sw = std::max(1.5f, s * 0.095f);

        const std::string g = LowerAscii(Glyph);

        if (g == "heart")
        {
            const float lobe = r * 0.54f;
            Dot(dl, { c.x - r * 0.36f, c.y - r * 0.20f }, lobe, col);
            Dot(dl, { c.x + r * 0.36f, c.y - r * 0.20f }, lobe, col);
            // Lower V body using thick converging strokes + center fill
            Line(dl, { c.x - r * 0.72f, c.y - r * 0.02f }, { c.x, c.y + r * 0.80f }, r * 0.52f, col);
            Line(dl, { c.x + r * 0.72f, c.y - r * 0.02f }, { c.x, c.y + r * 0.80f }, r * 0.52f, col);
            Dot(dl, { c.x, c.y + r * 0.10f }, r * 0.44f, col);
            Dot(dl, { c.x - r * 0.38f, c.y - r * 0.34f }, r * 0.16f, { hi.r, hi.g, hi.b, 0.85f });
        }
        else if (g == "bolt" || g == "stamina")
        {
            const UIVec2 p0{ c.x + r * 0.18f, c.y - r * 0.90f };
            const UIVec2 p1{ c.x - r * 0.55f, c.y + r * 0.06f };
            const UIVec2 p2{ c.x + r * 0.08f, c.y + r * 0.06f };
            const UIVec2 p3{ c.x - r * 0.22f, c.y + r * 0.92f };
            const UIVec2 p4{ c.x + r * 0.58f, c.y - r * 0.14f };
            const UIVec2 p5{ c.x - r * 0.02f, c.y - r * 0.14f };
            Line(dl, p0, p1, sw * 1.45f, col);
            Line(dl, p1, p2, sw * 1.35f, col);
            Line(dl, p2, p3, sw * 1.45f, col);
            Line(dl, p4, p3, sw * 1.05f, hi);
            Line(dl, p0, p5, sw * 1.05f, hi);
        }
        else if (g == "crystal" || g == "mana" || g == "gem" || g == "relic")
        {
            // Faceted glowing crystal diamond
            const UIVec2 top{ c.x, c.y - r * 0.92f };
            const UIVec2 bot{ c.x, c.y + r * 0.92f };
            const UIVec2 lft{ c.x - r * 0.68f, c.y };
            const UIVec2 rgt{ c.x + r * 0.68f, c.y };
            Line(dl, top, bot, r * 0.72f, col);
            Line(dl, top, lft, sw * 1.2f, hi);
            Line(dl, top, rgt, sw * 1.2f, col);
            Line(dl, lft, bot, sw * 1.2f, lo);
            Line(dl, rgt, bot, sw * 1.2f, lo);
            Line(dl, { c.x - r * 0.20f, c.y - r * 0.45f }, { c.x - r * 0.20f, c.y + r * 0.20f }, sw * 0.9f, { hi.r, hi.g, hi.b, 0.90f });
        }
        else if (g == "sword")
        {
            // Diagonal enchanted RPG sword (blade bottom-left -> top-right)
            const UIColor gold = UseSecondaryColor ? SecondaryColor : UIColor{ 0.92f, 0.75f, 0.34f, col.a };
            const UIVec2 tip{ c.x + r * 0.85f, c.y - r * 0.85f };
            const UIVec2 base{ c.x - r * 0.28f, c.y + r * 0.28f };
            const UIVec2 hilt{ c.x - r * 0.78f, c.y + r * 0.78f };
            // Blade + central bright fuller
            Line(dl, base, tip, sw * 1.85f, col);
            Line(dl, base + UIVec2(r * 0.08f, -r * 0.08f), tip, sw * 0.72f, hi);
            // Crossguard
            Line(dl, { c.x - r * 0.62f, c.y - r * 0.06f }, { c.x + r * 0.06f, c.y + r * 0.62f }, sw * 1.45f, gold);
            // Grip + pommel
            Line(dl, base, hilt, sw * 1.15f, { 0.48f, 0.32f, 0.18f, col.a });
            Dot(dl, hilt, sw * 0.85f, gold);
        }
        else if (g == "bow")
        {
            const UIColor wood = col;
            const UIColor strCol{ 0.88f, 0.92f, 0.96f, col.a * 0.85f };
            const UIVec2 top{ c.x - r * 0.38f, c.y - r * 0.82f };
            const UIVec2 bot{ c.x + r * 0.42f, c.y + r * 0.78f };
            // Curved bow stave
            dl.AddBezier(top, { c.x + r * 0.78f, c.y - r * 0.72f }, { c.x + r * 0.82f, c.y + r * 0.22f }, bot, sw * 1.45f, wood);
            // Bowstring
            Line(dl, top, bot, std::max(1.2f, sw * 0.55f), strCol);
            // Drawn arrow
            Line(dl, { c.x - r * 0.62f, c.y + r * 0.52f }, { c.x + r * 0.84f, c.y - r * 0.74f }, sw * 0.95f, hi);
            Dot(dl, { c.x + r * 0.84f, c.y - r * 0.74f }, sw * 0.75f, hi);
        }
        else if (g == "staff")
        {
            const UIColor wood{ 0.58f, 0.40f, 0.22f, col.a };
            Line(dl, { c.x - r * 0.75f, c.y + r * 0.82f }, { c.x + r * 0.40f, c.y - r * 0.36f }, sw * 1.35f, wood);
            // Glowing orb & halo at tip
            const UIVec2 orb{ c.x + r * 0.52f, c.y - r * 0.52f };
            Dot(dl, orb, r * 0.44f, { col.r, col.g, col.b, 0.32f });
            Dot(dl, orb, r * 0.30f, col);
            Dot(dl, { orb.x - r * 0.08f, orb.y - r * 0.08f }, r * 0.11f, hi);
        }
        else if (g == "potion")
        {
            // Alchemy flask
            const UIVec2 bulb{ c.x, c.y + r * 0.26f };
            const float br = r * 0.62f;
            // Cork & neck
            dl.AddRoundedRect({ c.x - r * 0.22f, c.y - r * 0.84f }, { c.x + r * 0.22f, c.y - r * 0.52f }, { 0.74f, 0.54f, 0.30f, col.a }, glm::vec4(2.0f));
            dl.AddRoundedRect({ c.x - r * 0.28f, c.y - r * 0.58f }, { c.x + r * 0.28f, c.y - r * 0.22f }, { 0.80f, 0.86f, 0.94f, 0.40f }, glm::vec4(2.0f), 1.2f, { 0.85f, 0.90f, 0.96f, 0.65f });
            // Glass bulb + glowing liquid
            Dot(dl, bulb, br, { 0.12f, 0.14f, 0.18f, 0.80f });
            dl.AddRoundedRectGradient({ bulb.x - br * 0.82f, bulb.y - br * 0.35f }, { bulb.x + br * 0.82f, bulb.y + br * 0.82f },
                hi, col, glm::vec4(br * 0.75f));
            dl.AddRoundedRect({ bulb.x - br, bulb.y - br }, { bulb.x + br, bulb.y + br }, { 0, 0, 0, 0 }, glm::vec4(br), 1.4f, { 0.85f, 0.92f, 0.98f, 0.65f });
            Dot(dl, { bulb.x - br * 0.34f, bulb.y - br * 0.10f }, br * 0.16f, { 1.0f, 1.0f, 1.0f, 0.75f });
        }
        else if (g == "torch" || g == "flame")
        {
            if (g == "torch")
            {
                Line(dl, { c.x - r * 0.42f, c.y + r * 0.86f }, { c.x + r * 0.14f, c.y + r * 0.02f }, sw * 1.6f, { 0.56f, 0.36f, 0.18f, col.a });
            }
            const UIVec2 fc = (g == "torch") ? UIVec2{ c.x + r * 0.24f, c.y - r * 0.34f } : c;
            const float fr = (g == "torch") ? r * 0.48f : r * 0.72f;
            Dot(dl, { fc.x, fc.y + fr * 0.14f }, fr * 0.78f, col);
            Line(dl, { fc.x, fc.y + fr * 0.45f }, { fc.x + fr * 0.06f, fc.y - fr * 0.95f }, fr * 0.58f, col);
            Dot(dl, { fc.x, fc.y + fr * 0.18f }, fr * 0.42f, hi);
        }
        else if (g == "shield")
        {
            const UIVec2 p0{ c.x - r * 0.72f, c.y - r * 0.66f };
            const UIVec2 p1{ c.x + r * 0.72f, c.y - r * 0.66f };
            const UIVec2 p2{ c.x + r * 0.66f, c.y + r * 0.14f };
            const UIVec2 p3{ c.x, c.y + r * 0.88f };
            const UIVec2 p4{ c.x - r * 0.66f, c.y + r * 0.14f };
            dl.AddRoundedRectGradient({ p0.x + 1.0f, p0.y + 1.0f }, { p1.x - 1.0f, c.y + r * 0.25f },
                { col.r, col.g, col.b, 0.88f }, { lo.r, lo.g, lo.b, 0.92f }, glm::vec4(2.0f, 2.0f, r * 0.55f, r * 0.55f));
            Line(dl, p0, p1, sw * 1.15f, hi);
            Line(dl, p1, p2, sw * 1.15f, hi);
            Line(dl, p2, p3, sw * 1.15f, hi);
            Line(dl, p3, p4, sw * 1.15f, hi);
            Line(dl, p4, p0, sw * 1.15f, hi);
            // Center vertical boss
            Line(dl, { c.x, c.y - r * 0.46f }, { c.x, c.y + r * 0.56f }, sw * 0.95f, { 1.0f, 1.0f, 1.0f, 0.55f });
        }
        else if (g == "cube" || g == "block" || g == "grass")
        {
            // Iconic blocky Minecraft grass cube!
            const UIColor grassTop = UseCustomColor ? Color : UIColor{ 0.38f, 0.78f, 0.24f, 1.0f };
            const UIColor grassRim = Brighten(grassTop, 0.28f);
            const UIColor dirtBase = UseSecondaryColor ? SecondaryColor : UIColor{ 0.52f, 0.34f, 0.19f, 1.0f };
            const UIColor dirtDark = Darken(dirtBase, 0.72f);
            const float half = r * 0.86f;
            const UIVec2 bMin{ c.x - half, c.y - half };
            const UIVec2 bMax{ c.x + half, c.y + half };
            const float grassH = half * 0.62f;
            // Dirt body
            dl.AddRoundedRectGradient(bMin, bMax, dirtBase, dirtDark, glm::vec4(2.0f), 1.5f, { 0.16f, 0.12f, 0.08f, 0.95f });
            // Grass sod top + jagged voxel overhangs
            dl.AddRoundedRectGradient(bMin, { bMax.x, bMin.y + grassH }, grassRim, grassTop, glm::vec4(2.0f, 2.0f, 0.0f, 0.0f));
            const float step = (half * 2.0f) / 4.0f;
            dl.AddRoundedRect({ bMin.x + step * 0.3f, bMin.y + grassH - 1.0f }, { bMin.x + step * 1.3f, bMin.y + grassH + step * 0.55f }, grassTop);
            dl.AddRoundedRect({ bMin.x + step * 2.2f, bMin.y + grassH - 1.0f }, { bMin.x + step * 3.3f, bMin.y + grassH + step * 0.75f }, grassTop);
            // Subtle voxel pebbles in dirt
            dl.AddRoundedRect({ bMin.x + step * 0.6f, bMax.y - step * 1.2f }, { bMin.x + step * 1.3f, bMax.y - step * 0.6f }, dirtDark);
            dl.AddRoundedRect({ bMax.x - step * 1.5f, bMax.y - step * 1.6f }, { bMax.x - step * 0.7f, bMax.y - step * 1.0f }, { 0.66f, 0.48f, 0.30f, 0.75f });
            // Crisp top highlight bevel
            dl.AddRoundedRect({ bMin.x + 1.5f, bMin.y + 1.5f }, { bMax.x - 1.5f, bMin.y + 3.2f }, { 1.0f, 1.0f, 1.0f, 0.38f });
        }
        else if (g == "pickaxe")
        {
            Line(dl, { c.x - r * 0.76f, c.y + r * 0.78f }, { c.x + r * 0.42f, c.y - r * 0.42f }, sw * 1.35f, { 0.58f, 0.39f, 0.21f, col.a });
            dl.AddBezier({ c.x - r * 0.45f, c.y - r * 0.72f }, { c.x + r * 0.46f, c.y - r * 0.76f },
                         { c.x + r * 0.78f, c.y - r * 0.42f }, { c.x + r * 0.74f, c.y + r * 0.44f }, sw * 1.85f, col);
            dl.AddBezier({ c.x - r * 0.28f, c.y - r * 0.62f }, { c.x + r * 0.36f, c.y - r * 0.64f },
                         { c.x + r * 0.62f, c.y - r * 0.36f }, { c.x + r * 0.60f, c.y + r * 0.24f }, sw * 0.65f, hi);
        }
        else if (g == "ring")
        {
            const float rr = r * 0.62f;
            dl.AddRoundedRect({ c.x - rr, c.y - rr + r * 0.14f }, { c.x + rr, c.y + rr + r * 0.14f },
                { 0, 0, 0, 0 }, glm::vec4(rr), sw * 1.4f, col);
            const UIColor gemCol = UseSecondaryColor ? SecondaryColor : UIColor{ 0.22f, 0.78f, 0.98f, col.a };
            Dot(dl, { c.x, c.y - rr + r * 0.04f }, r * 0.28f, gemCol);
            Dot(dl, { c.x - r * 0.06f, c.y - rr - r * 0.02f }, r * 0.10f, { 1.0f, 1.0f, 1.0f, 0.85f });
        }
        else if (g == "crown")
        {
            const UIVec2 bl{ c.x - r * 0.76f, c.y + r * 0.56f };
            const UIVec2 br{ c.x + r * 0.76f, c.y + r * 0.56f };
            const UIVec2 tl{ c.x - r * 0.82f, c.y - r * 0.36f };
            const UIVec2 tm{ c.x, c.y - r * 0.66f };
            const UIVec2 tr{ c.x + r * 0.82f, c.y - r * 0.36f };
            const UIVec2 ml{ c.x - r * 0.36f, c.y + r * 0.08f };
            const UIVec2 mr{ c.x + r * 0.36f, c.y + r * 0.08f };
            dl.AddRoundedRect({ bl.x, c.y + r * 0.18f }, { br.x, br.y }, col, glm::vec4(2.0f));
            Line(dl, bl, tl, sw * 1.3f, col);
            Line(dl, tl, ml, sw * 1.3f, col);
            Line(dl, ml, tm, sw * 1.4f, hi);
            Line(dl, tm, mr, sw * 1.4f, hi);
            Line(dl, mr, tr, sw * 1.3f, col);
            Line(dl, tr, br, sw * 1.3f, col);
            Dot(dl, tm, sw * 0.75f, hi);
        }
        else if (g == "coin")
        {
            Dot(dl, c, r * 0.86f, col);
            dl.AddRoundedRect({ c.x - r * 0.60f, c.y - r * 0.60f }, { c.x + r * 0.60f, c.y + r * 0.60f },
                { 0, 0, 0, 0 }, glm::vec4(r * 0.60f), 1.4f, hi);
            Line(dl, { c.x, c.y - r * 0.32f }, { c.x, c.y + r * 0.32f }, sw * 1.0f, lo);
        }
        else if (g == "compass" || g == "pin")
        {
            dl.AddRoundedRect({ c.x - r * 0.84f, c.y - r * 0.84f }, { c.x + r * 0.84f, c.y + r * 0.84f },
                { col.r, col.g, col.b, 0.14f }, glm::vec4(r * 0.84f), sw * 0.95f, col);
            Line(dl, { c.x, c.y - r * 0.56f }, { c.x, c.y }, sw * 1.25f, hi);
            Line(dl, { c.x, c.y }, { c.x, c.y + r * 0.56f }, sw * 1.0f, lo);
            Dot(dl, c, sw * 0.65f, col);
        }
        else if (g == "check")
        {
            Line(dl, { c.x - r * 0.68f, c.y + r * 0.04f }, { c.x - r * 0.16f, c.y + r * 0.56f }, sw * 1.35f, col);
            Line(dl, { c.x - r * 0.16f, c.y + r * 0.56f }, { c.x + r * 0.72f, c.y - r * 0.54f }, sw * 1.35f, col);
        }
        else if (g == "play")
        {
            Line(dl, { c.x - r * 0.48f, c.y - r * 0.66f }, { c.x - r * 0.48f, c.y + r * 0.66f }, sw * 1.4f, col);
            Line(dl, { c.x - r * 0.44f, c.y - r * 0.64f }, { c.x + r * 0.68f, c.y }, sw * 1.4f, col);
            Line(dl, { c.x - r * 0.44f, c.y + r * 0.64f }, { c.x + r * 0.68f, c.y }, sw * 1.4f, col);
            Line(dl, { c.x - r * 0.24f, c.y - r * 0.34f }, { c.x + r * 0.32f, c.y }, sw * 1.6f, col);
            Line(dl, { c.x - r * 0.24f, c.y + r * 0.34f }, { c.x + r * 0.32f, c.y }, sw * 1.6f, col);
        }
        else if (g == "user")
        {
            Dot(dl, { c.x, c.y - r * 0.34f }, r * 0.36f, col);
            dl.AddRoundedRect({ c.x - r * 0.68f, c.y + r * 0.14f }, { c.x + r * 0.68f, c.y + r * 0.80f },
                col, glm::vec4(r * 0.55f, r * 0.55f, 2.0f, 2.0f));
        }
        else if (g == "lock")
        {
            dl.AddRoundedRect({ c.x - r * 0.42f, c.y - r * 0.82f }, { c.x + r * 0.42f, c.y + r * 0.04f },
                { 0, 0, 0, 0 }, glm::vec4(r * 0.42f, r * 0.42f, 0.0f, 0.0f), sw * 1.05f, col);
            dl.AddRoundedRect({ c.x - r * 0.68f, c.y - r * 0.16f }, { c.x + r * 0.68f, c.y + r * 0.82f },
                col, glm::vec4(3.0f));
            Dot(dl, { c.x, c.y + r * 0.30f }, r * 0.16f, lo);
        }
        else if (g == "monitor" || g == "video")
        {
            dl.AddRoundedRect({ c.x - r * 0.86f, c.y - r * 0.68f }, { c.x + r * 0.86f, c.y + r * 0.36f },
                { col.r, col.g, col.b, 0.16f }, glm::vec4(3.0f), sw * 0.95f, col);
            Line(dl, { c.x, c.y + r * 0.38f }, { c.x, c.y + r * 0.72f }, sw * 1.1f, col);
            Line(dl, { c.x - r * 0.44f, c.y + r * 0.72f }, { c.x + r * 0.44f, c.y + r * 0.72f }, sw * 1.1f, col);
        }
        else if (g == "speaker" || g == "audio")
        {
            dl.AddRoundedRect({ c.x - r * 0.78f, c.y - r * 0.28f }, { c.x - r * 0.26f, c.y + r * 0.28f }, col, glm::vec4(1.5f));
            Line(dl, { c.x - r * 0.30f, c.y - r * 0.24f }, { c.x + r * 0.16f, c.y - r * 0.66f }, sw * 1.25f, col);
            Line(dl, { c.x - r * 0.30f, c.y + r * 0.24f }, { c.x + r * 0.16f, c.y + r * 0.66f }, sw * 1.25f, col);
            Line(dl, { c.x + r * 0.16f, c.y - r * 0.66f }, { c.x + r * 0.16f, c.y + r * 0.66f }, sw * 1.25f, col);
            dl.AddBezier({ c.x + r * 0.44f, c.y - r * 0.38f }, { c.x + r * 0.68f, c.y - r * 0.14f },
                         { c.x + r * 0.68f, c.y + r * 0.14f }, { c.x + r * 0.44f, c.y + r * 0.38f }, sw * 0.9f, hi);
        }
        else if (g == "gamepad" || g == "controls")
        {
            dl.AddRoundedRect({ c.x - r * 0.88f, c.y - r * 0.44f }, { c.x + r * 0.88f, c.y + r * 0.48f },
                { col.r, col.g, col.b, 0.20f }, glm::vec4(r * 0.44f), sw * 0.95f, col);
            Line(dl, { c.x - r * 0.56f, c.y + r * 0.02f }, { c.x - r * 0.20f, c.y + r * 0.02f }, sw * 0.9f, col);
            Line(dl, { c.x - r * 0.38f, c.y - r * 0.16f }, { c.x - r * 0.38f, c.y + r * 0.20f }, sw * 0.9f, col);
            Dot(dl, { c.x + r * 0.34f, c.y - r * 0.10f }, sw * 0.65f, hi);
            Dot(dl, { c.x + r * 0.52f, c.y + r * 0.12f }, sw * 0.65f, col);
        }
        else if (g == "quest" || g == "diamond")
        {
            const UIVec2 t{ c.x, c.y - r * 0.82f };
            const UIVec2 b{ c.x, c.y + r * 0.82f };
            const UIVec2 l{ c.x - r * 0.64f, c.y };
            const UIVec2 rt{ c.x + r * 0.64f, c.y };
            Line(dl, t, rt, sw * 1.15f, col);
            Line(dl, rt, b, sw * 1.15f, col);
            Line(dl, b, l, sw * 1.15f, col);
            Line(dl, l, t, sw * 1.15f, col);
            Dot(dl, c, r * 0.24f, hi);
        }
        else
        {
            // Default: 4-point sparkle Star
            Line(dl, { c.x, c.y - r * 0.88f }, { c.x, c.y + r * 0.88f }, sw * 1.2f, col);
            Line(dl, { c.x - r * 0.88f, c.y }, { c.x + r * 0.88f, c.y }, sw * 1.2f, col);
            Line(dl, { c.x - r * 0.44f, c.y - r * 0.44f }, { c.x + r * 0.44f, c.y + r * 0.44f }, sw * 0.85f, hi);
            Line(dl, { c.x + r * 0.44f, c.y - r * 0.44f }, { c.x - r * 0.44f, c.y + r * 0.44f }, sw * 0.85f, hi);
            Dot(dl, c, r * 0.22f, hi);
        }
    }

    void UIIcon::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Glyph, Size, UseCustomColor, Color, UseSecondaryColor, SecondaryColor, StrokeWidth);
    }
}

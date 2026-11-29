#include "NoxUI/Widgets/UIInspector.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIReflection.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    UIInspectorOverlay::UIInspectorOverlay()
    {
        HitTestMode = UIHitTestMode::None;
        DrawBackground = false;
        WidthMode = UISizeMode::Fill;
        HeightMode = UISizeMode::Fill;
    }

    void UIInspectorOverlay::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        const UIContext* ctx = UIContext::GetCurrent();
        Ref<UIElement> locked = Target.Lock();
        const UIElement* target = locked ? locked.get() : (ctx ? ctx->GetHovered() : nullptr);
        if (!target || target == this)
            return;

        const UIRect b = target->GetBounds();
        if (b.Width() <= 0.0f || b.Height() <= 0.0f)
            return;

        if (ShowBoxModel)
        {
            // Margin box (orange)
            const UIRect marginRect{
                { b.Min.x - target->Margin.Left, b.Min.y - target->Margin.Top },
                { b.Max.x + target->Margin.Right, b.Max.y + target->Margin.Bottom }
            };
            if (target->Margin.Horizontal() > 0.0f || target->Margin.Vertical() > 0.0f)
            {
                drawList.AddRoundedRect(marginRect.Min, marginRect.Max,
                                        { 0.96f, 0.62f, 0.20f, 0.16f }, glm::vec4(0.0f),
                                        1.0f, { 0.96f, 0.62f, 0.20f, 0.70f });
            }

            // Bounds + Padding box (green fill) & Content box (blue border)
            const UIRect contentRect = b.Inset(target->Padding);
            drawList.AddRoundedRect(b.Min, b.Max,
                                    { 0.24f, 0.78f, 0.45f, 0.14f }, glm::vec4(0.0f),
                                    1.0f, { 0.24f, 0.56f, 0.96f, 0.90f });
            if (target->Padding.Horizontal() > 0.0f || target->Padding.Vertical() > 0.0f)
            {
                drawList.AddRoundedRect(contentRect.Min, contentRect.Max,
                                        { 0.24f, 0.56f, 0.96f, 0.14f }, glm::vec4(0.0f),
                                        1.0f, { 0.24f, 0.56f, 0.96f, 0.75f });
            }
        }

        if (!ShowInfoCard)
            return;

        const UIRegistry& reg = UIRegistry::Get();
        const std::string_view tag = reg.GetTagName(*target);

        std::vector<std::string> lines;
        std::string header = "<" + std::string(tag) + ">";
        if (!target->Name.empty())
            header += " #" + target->Name;
        if (!target->StyleClass.empty())
            header += " ." + target->StyleClass;
        for (const std::string& cls : target->StyleClasses)
            header += " ." + cls;
        lines.push_back(std::move(header));

        char dims[96];
        std::snprintf(dims, sizeof(dims), "%.0f x %.0f  @ (%.0f, %.0f)",
                      static_cast<double>(b.Width()), static_cast<double>(b.Height()),
                      static_cast<double>(b.Min.x), static_cast<double>(b.Min.y));
        lines.emplace_back(dims);

        std::string textVal;
        if (reg.GetProperty(*target, "Text", textVal) && !textVal.empty())
            lines.push_back("Text: \"" + textVal + "\"");

        constexpr float kFontSize = 13.5f;
        constexpr float kPad = 8.0f;
        constexpr float kLineH = 18.0f;
        float maxW = 0.0f;
        for (const std::string& line : lines)
            maxW = std::max(maxW, UILabel::MeasureText(line, nullptr, kFontSize).x);

        const float cardW = maxW + kPad * 2.0f;
        const float cardH = static_cast<float>(lines.size()) * kLineH + kPad * 2.0f;
        const UIVec2 vp = ctx ? ctx->GetViewportSize() : UIVec2{ 1280.0f, 720.0f };

        float x = std::clamp(b.Min.x, 6.0f, std::max(6.0f, vp.x - cardW - 6.0f));
        float y = b.Min.y - cardH - 6.0f;
        if (y < 6.0f)
            y = std::min(b.Max.y + 6.0f, std::max(6.0f, vp.y - cardH - 6.0f));

        const UIStyleBox card = theme.Resolve("Tooltip", "", UIState::Normal);
        drawList.AddRoundedRect({ x, y }, { x + cardW, y + cardH },
                                card.FillColor, glm::vec4(4.0f), 1.0f,
                                theme.GetToken("Accent", { 0.24f, 0.56f, 0.96f, 1.0f }),
                                { 0.0f, 0.0f, 0.0f, 0.4f }, { 0.0f, 3.0f }, 8.0f);

        float ty = y + kPad;
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const UIColor col = (i == 0) ? theme.GetToken("Accent", { 0.35f, 0.65f, 1.0f, 1.0f }) : card.TextColor;
            drawList.AddText(lines[i], nullptr, { x + kPad, ty }, kFontSize, col);
            ty += kLineH;
        }
    }

    void UIInspectorOverlay::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        Ref<UIElement> locked = Target.Lock();
        const UIContext* ctx = UIContext::GetCurrent();
        const UIElement* target = locked ? locked.get() : (ctx ? ctx->GetHovered() : nullptr);
        h(ShowBoxModel, ShowInfoCard, static_cast<const void*>(target));
        if (target)
            h(target->GetBounds(), target->Margin, target->Padding);
    }
}

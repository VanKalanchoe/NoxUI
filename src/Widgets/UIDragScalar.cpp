#include "NoxUI/Widgets/UIDragScalar.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    namespace
    {
        constexpr float kScrubThreshold = 6.0f; // pixels the pointer moves before a press is a drag and not a click (ImGui-like tolerance)
    }

    UIDragScalar::UIDragScalar(float value, float speed, std::function<void(float)> onChanged)
        : Value(value), Speed(speed), OnChanged(std::move(onChanged))
    {
        StyleClass = "DragScalar";
        DrawBackground = true;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;
    }

    void UIDragScalar::SetValue(float next)
    {
        if (Step > 0.0f)
            next = std::round(next / Step) * Step;
        if (HasRange())
            next = std::clamp(next, Min, Max);
        if (Mixed || next != Value)
        {
            Mixed = false;
            Value = next;
            if (OnChanged)
                OnChanged(Value);
        }
    }

    std::string UIDragScalar::DisplayText() const
    {
        if (Mixed) return "-";
        std::string text;
        try
        {
            text = std::vformat(Format, std::make_format_args(Value));
        }
        catch (const std::format_error&)
        {
            text = std::format("{:.3f}", Value);
        }
        if (TrimZeros)
        {
            const size_t dot = text.find('.');
            if (dot != std::string::npos && text.find_first_of("eE") == std::string::npos)
            {
                size_t end = text.size();
                while (end > dot + 2 && text[end - 1] == '0')
                    --end;
                text.resize(end);
            }
            if (GetResolvedStyle().Metric("trim_integer", 0.0f) > 0.0f && text.ends_with(".0"))
                text.resize(text.size() - 2);
            if (text == "-0")
                text = "0";
            if (text == "-0.0")
                text = "0.0";
        }
        return text;
    }

    float UIDragScalar::TextSize() const
    {
        return FontSize > 0.0f ? FontSize : GetResolvedStyle().FontSize;
    }

    float UIDragScalar::PrefixBadge() const
    {
        return Prefix.empty() ? 0.0f : GetResolvedStyle().Metric("prefix_badge", 0.0f);
    }

    float UIDragScalar::PrefixInset() const
    {
        return GetResolvedStyle().Metric("prefix_inset", 6.0f);
    }

    float UIDragScalar::PrefixWidth() const
    {
        if (Prefix.empty())
            return 0.0f;
        if (const float badge = PrefixBadge(); badge > 0.0f)
            return PrefixInset() + badge;
        const float fontSize = std::max(13.0f, TextSize() - 1.0f);
        const UIVec2 pSize = UILabel::MeasureText(Prefix, nullptr, fontSize);
        return std::max(GetResolvedStyle().Metric("prefix_width", 19.0f), pSize.x + 10.0f);
    }

    bool UIDragScalar::IsOverPrefix(const UIVec2& pos) const
    {
        if (Prefix.empty())
            return false;
        const UIRect& b = GetBounds();
        return b.Contains(pos) && pos.x <= b.Min.x + PrefixWidth();
    }

    float UIDragScalar::TextLeft() const
    {
        const UIStyleBox& style = GetResolvedStyle();
        const UIRect& b = GetBounds();
        if (Prefix.empty())
            return b.Min.x + style.Padding.Left + (Stripe.a > 0.0f ? 3.0f : 0.0f);
        return b.Min.x + PrefixWidth() + (PrefixBadge() > 0.0f ? PrefixInset() : style.Metric("prefix_gap", 5.0f));
    }

    float UIDragScalar::ValueOrigin(std::string_view text, float right) const
    {
        const float left = TextLeft();
        const auto& style = GetResolvedStyle();
        if (style.Metric("value_right", 0.0f) <= 0.0f)
            return left;
        const float width = UILabel::MeasureText(text, nullptr, TextSize()).x;
        const float aligned = right - style.Metric("value_inset", 0.0f) - width;
        if (!m_Editing || width <= right - left)
            return std::max(left, aligned);
        // Scroll a long edit to the caret. Hit testing uses the same origin as paint.
        const float before = UILabel::MeasureText(text.substr(0, std::min(m_Cursor, text.size())), nullptr, TextSize()).x;
        return std::min(left, right - before - 2.0f);
    }

    void UIDragScalar::BeginEdit()
    {
        m_Editing = true;
        m_Pressed = false;
        m_Scrubbing = false;
        m_SelectAll = true;
        m_BlinkTimer = 0.0f;
        // The value itself, not its rounded display: what is typed over is what the field really holds.
        m_EditText = Mixed ? std::string() : Step >= 1.0f ? std::format("{:.0f}", Value) : std::format("{}", Value);
        m_Cursor = m_EditText.size();
    }

    void UIDragScalar::CommitEdit(bool apply)
    {
        if (!m_Editing)
            return;
        m_Editing = false;
        m_SelectAll = false;
        if (!apply || m_EditText.empty())
            return;

        float parsed = 0.0f;
        const char* begin = m_EditText.data();
        const char* end = begin + m_EditText.size();
        while (begin < end && (*begin == ' ' || *begin == '\t'))
            ++begin;
        const auto [ptr, ec] = std::from_chars(begin, end, parsed);
        if (ec == std::errc{} && ptr != begin && std::isfinite(parsed))
        {
            SetValue(parsed);
            if (OnCommitted)
                OnCommitted(Value); // (a typed value)
        }
    }

    void UIDragScalar::OnUpdate(float dt)
    {
        if (m_Editing)
        {
            m_BlinkTimer += dt;
            if (!HasState(GetState(), UIState::Focused))
                CommitEdit();
        }
        // The button was released somewhere the field did not hear of (the pointer capture was taken away).
        if (m_Pressed && !HasState(GetState(), UIState::Pressed))
        {
            m_Pressed = false;
            m_Scrubbing = false;
        }
    }

    void UIDragScalar::OnFocusChanged(bool focused)
    {
        // Leaving the field applies what was typed, right away (its popup may be gone by the next frame).
        if (!focused)
            CommitEdit(true);
    }

    UICursorShape UIDragScalar::GetCursorShape(const UIVec2& pos) const
    {
        if (m_Editing || !IsEnabled())
            return UICursorShape::Default;
        if ((ResetOnPrefixClick || OnPrefixClick) && IsOverPrefix(pos))
            return UICursorShape::Default;
        return UICursorShape::ResizeEW;
    }

    bool UIDragScalar::OnPointerDown(const UIPointerEvent& e)
    {
        if (e.Button != 1 || !IsEnabled())
            return UIElement::OnPointerDown(e);

        if ((ResetOnPrefixClick || OnPrefixClick) && IsOverPrefix(e.Position))
        {
            if (m_Editing)
                CommitEdit(false);
            if (UIContext* ctx = UIContext::GetCurrent())
                ctx->CancelPendingDrag();
            if (OnPrefixClick)
                OnPrefixClick();
            else
            {
                SetValue(DefaultValue);
                if (OnCommitted)
                    OnCommitted(Value);
            }
            return true;
        }

        // ImGui-style Ctrl+Click enters text editing immediately on press with all text selected.
        if (!m_Editing && (e.Modifiers & UIMod::Ctrl) != 0)
        {
            if (UIContext* ctx = UIContext::GetCurrent())
                ctx->CancelPendingDrag();
            BeginEdit();
            return true;
        }

        if (m_Editing)
        {
            // A click in the text puts the caret between the two nearest characters.
            const float x = e.Position.x - ValueOrigin(m_EditText, GetBounds().Max.x - 2.0f);
            size_t best = 0;
            float bestDist = std::abs(x);
            for (size_t i = 1; i <= m_EditText.size(); ++i)
            {
                const float w = UILabel::MeasureText(std::string_view(m_EditText).substr(0, i), nullptr, TextSize()).x;
                if (std::abs(x - w) < bestDist)
                {
                    bestDist = std::abs(x - w);
                    best = i;
                }
            }
            m_Cursor = best;
            m_SelectAll = false;
            m_BlinkTimer = 0.0f;
            return true;
        }

        m_Pressed = true;
        m_Scrubbing = false;
        m_PressX = e.Position.x;
        m_ScrubValue = Value;
        // The field's own drag: not a drag-and-drop of whatever it sits in.
        if (UIContext* ctx = UIContext::GetCurrent())
            ctx->CancelPendingDrag();
        return true;
    }

    bool UIDragScalar::OnPointerMove(const UIPointerEvent& e)
    {
        m_HoverPrefix = !m_Pressed && !m_Editing && IsEnabled() && (ResetOnPrefixClick || OnPrefixClick) && IsOverPrefix(e.Position);
        if (!m_Pressed || m_Editing || !IsEnabled())
            return UIElement::OnPointerMove(e);

        if (!m_Scrubbing)
        {
            if (std::abs(e.Position.x - m_PressX) < kScrubThreshold)
                return true;
            m_Scrubbing = true; // from here on; the threshold's pixels are not applied, so the value does not jump
            return true;
        }

        // With a fill bar the field's width is the range; without, Speed per pixel.
        float perPixel = Speed;
        if (ShowFill && HasRange())
            perPixel = (Max - Min) / std::max(60.0f, GetBounds().Width());
        if ((e.Modifiers & UIMod::Shift) != 0)
            perPixel *= 0.1f;

        m_ScrubValue += e.Delta.x * perPixel;
        if (HasRange())
            m_ScrubValue = std::clamp(m_ScrubValue, Min, Max);
        SetValue(m_ScrubValue);
        return true;
    }

    bool UIDragScalar::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button != 1 || !m_Pressed)
            return UIElement::OnPointerUp(e);

        const bool clicked = !m_Scrubbing && GetBounds().Contains(e.Position);
        const bool scrubbed = m_Scrubbing;
        m_Pressed = false;
        m_Scrubbing = false;
        if (clicked && IsEnabled())
            BeginEdit();
        if (scrubbed && OnCommitted)
            OnCommitted(Value); // (a drag ended: the value it ended at)
        return true;
    }

    bool UIDragScalar::OnPointerLeave(const UIPointerEvent& e)
    {
        m_HoverPrefix = false;
        return UIElement::OnPointerLeave(e);
    }

    bool UIDragScalar::OnKeyDown(const UIKeyEvent& e)
    {
        if (!IsEnabled())
            return false;

        const UIKey key = static_cast<UIKey>(e.KeyCode);
        if (!m_Editing)
        {
            if (key == UIKey::Return || key == UIKey::KeypadEnter || key == UIKey::F2)
            {
                BeginEdit();
                return true;
            }
            return false;
        }

        m_Cursor = std::min(m_Cursor, m_EditText.size());
        m_BlinkTimer = 0.0f;

        if ((e.Modifiers & UIMod::Ctrl) != 0)
        {
            if (key == UIKey::A)
            {
                m_SelectAll = true;
                m_Cursor = m_EditText.size();
                return true;
            }
            if (key == UIKey::C)
            {
                if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().SetClipboardText && !m_EditText.empty())
                    ctx->GetPlatformCallbacks().SetClipboardText(m_EditText);
                return true;
            }
            if (key == UIKey::X)
            {
                if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().SetClipboardText && !m_EditText.empty())
                    ctx->GetPlatformCallbacks().SetClipboardText(m_EditText);
                m_EditText.clear();
                m_Cursor = 0;
                m_SelectAll = false;
                return true;
            }
            if (key == UIKey::V)
            {
                if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().GetClipboardText)
                {
                    std::string clip = ctx->GetPlatformCallbacks().GetClipboardText();
                    std::erase_if(clip, [](char c) { return c == '\r' || c == '\n' || c == ' '; });
                    if (!clip.empty())
                    {
                        if (m_SelectAll)
                        {
                            m_EditText.clear();
                            m_Cursor = 0;
                            m_SelectAll = false;
                        }
                        m_Cursor = std::min(m_Cursor, m_EditText.size());
                        m_EditText.insert(m_Cursor, clip);
                        m_Cursor += clip.size();
                    }
                }
                return true;
            }
        }

        switch (key)
        {
        case UIKey::Left:
            if (m_SelectAll) { m_Cursor = 0; m_SelectAll = false; }
            else if (m_Cursor > 0) --m_Cursor;
            return true;
        case UIKey::Right:
            if (m_SelectAll) { m_Cursor = m_EditText.size(); m_SelectAll = false; }
            else if (m_Cursor < m_EditText.size()) ++m_Cursor;
            return true;
        case UIKey::Home:
            m_SelectAll = false;
            m_Cursor = 0;
            return true;
        case UIKey::End:
            m_SelectAll = false;
            m_Cursor = m_EditText.size();
            return true;
        case UIKey::Backspace:
            if (m_SelectAll)
            {
                m_EditText.clear();
                m_Cursor = 0;
                m_SelectAll = false;
            }
            else if (m_Cursor > 0)
            {
                m_EditText.erase(m_Cursor - 1, 1);
                --m_Cursor;
            }
            return true;
        case UIKey::Delete:
            if (m_SelectAll)
            {
                m_EditText.clear();
                m_Cursor = 0;
                m_SelectAll = false;
            }
            else if (m_Cursor < m_EditText.size())
                m_EditText.erase(m_Cursor, 1);
            return true;
        case UIKey::Return:
        case UIKey::KeypadEnter:
            CommitEdit(true);
            return true;
        case UIKey::Escape:
            CommitEdit(false);
            return true;
        default:
            return false;
        }
    }

    bool UIDragScalar::OnTextInput(std::string_view text)
    {
        if (!IsEnabled())
            return false;

        auto accepted = [](char c)
        {
            return (c >= '0' && c <= '9') || c == '.' || c == ',' || c == '-' || c == '+' || c == 'e' || c == 'E';
        };

        if (!m_Editing)
        {
            // Focused by Tab and a number is typed: that starts the edit (and replaces the value).
            const bool startsNumber = !text.empty() && ((text[0] >= '0' && text[0] <= '9') || text[0] == '-' || text[0] == '.' || text[0] == ',');
            if (!startsNumber || !HasState(GetState(), UIState::Focused))
                return false;
            BeginEdit();
        }

        m_Cursor = std::min(m_Cursor, m_EditText.size());
        for (char c : text)
        {
            if (!accepted(c))
                continue;
            if (c == ',')
                c = '.'; // a keyboard whose decimal key types a comma
            if (m_SelectAll)
            {
                m_EditText.clear();
                m_Cursor = 0;
                m_SelectAll = false;
            }
            m_EditText.insert(m_Cursor, 1, c);
            ++m_Cursor;
            m_BlinkTimer = 0.0f;
        }
        return true;
    }

    float UIDragScalar::FormattedWidth() const
    {
        const auto& style = GetResolvedStyle();
        const float suffix = Suffix.empty() ? 0.f :
            UILabel::MeasureText(Suffix, nullptr, std::max(10.f, TextSize() - 2.f)).x + 10.f + style.Padding.Right - 2.f;
        return TextLeft() - GetBounds().Min.x + UILabel::MeasureText(DisplayText(), nullptr, TextSize()).x
             + style.Metric("value_inset", 0.f) + 2.f + suffix;
    }

    UIVec2 UIDragScalar::ComputeDesiredSize()
    {
        const UIStyleBox& style = GetResolvedStyle();
        const float tagW = Prefix.empty() ? 0.0f : (PrefixWidth() + style.Metric("prefix_gap", 5.0f));
        const float minimum = style.Metric("value_min_width", 0.0f);
        if (minimum > 0.0f)
            return { std::max(MinSize.x, tagW + minimum + style.Metric("value_inset", 0.0f)), TextSize() + style.Padding.Vertical() };
        return {
            std::max(MinSize.x, tagW + TextSize() * 2.2f + style.Padding.Horizontal()),
            TextSize() + style.Padding.Vertical()
        };
    }

    void UIDragScalar::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);

        const UIStyleBox& style = GetResolvedStyle();
        const UIRect& b = GetBounds();
        const UIColor accent = theme.GetToken("Accent", { 0.259f, 0.529f, 0.961f, 1.0f });
        const glm::vec4 radii = style.CornerRadius.ToVec4();
        float tagRight = b.Min.x;

        if (const float badge = PrefixBadge(); badge > 0.0f)
        {
            // The letter in a small square inside the field, the field's own fill around it.
            const float x0 = b.Min.x + PrefixInset();
            const float y0 = std::round((b.Min.y + b.Max.y - badge) * 0.5f);
            const bool hot = m_HoverPrefix && IsEnabled();
            const UIColor plain = theme.GetToken(hot ? "AxisBadgeHover" : "AxisBadge", theme.GetToken("AxisBadge", PrefixColor));
            const float tint = std::clamp(style.Metric("prefix_badge_tint", 0.0f), 0.0f, 1.0f);
            UIColor badgeFill = plain;
            UIColor letterColor = theme.GetToken("AxisBadgeText", { 1.0f, 1.0f, 1.0f, 1.0f });
            if (tint > 0.0f)
            {
                // The axis colour (solid: no see-through over the field), one step lighter under the mouse.
                const UIColor axis = PrefixColorToken.empty() ? PrefixColor : theme.GetToken(PrefixColorToken, PrefixColor);
                badgeFill = glm::mix(theme.GetToken("AxisBadge", plain), axis, tint);
                if (hot)
                    badgeFill = glm::mix(badgeFill, UIColor{ 1.0f, 1.0f, 1.0f, 1.0f }, style.Metric("prefix_badge_hover_lighten", 0.15f));
                badgeFill.a = 1.0f;
                letterColor = theme.GetToken("AxisBadgeTextOn", { 1.0f, 1.0f, 1.0f, 1.0f });
            }
            drawList.AddRoundedRect({ x0, y0 }, { x0 + badge, y0 + badge }, badgeFill, glm::vec4(style.Metric("prefix_badge_radius", 5.0f)));
            const float letterSize = style.Metric("prefix_font_size", std::max(11.0f, TextSize() - 3.0f));
            const UIVec2 pSize = UILabel::MeasureText(Prefix, nullptr, letterSize);
            drawList.AddText(Prefix, nullptr, { x0 + (badge - pSize.x) * 0.5f, y0 + (badge - pSize.y) * 0.5f }, letterSize, letterColor);
        }
        else if (!Prefix.empty())
        {
            const float tagW = PrefixWidth();
            const float prefixFontSize = style.Metric("prefix_font_size", std::max(13.0f, TextSize() - 1.0f));
            const float inset = std::clamp(style.Metric("prefix_edge_inset", 1.0f), 0.0f, tagW * 0.5f);
            const UIVec2 pSize = UILabel::MeasureText(Prefix, nullptr, prefixFontSize);
            const UIColor axis = PrefixColorToken.empty() ? PrefixColor : theme.GetToken(PrefixColorToken, PrefixColor);
            const UIColor pillColor = (m_HoverPrefix && IsEnabled())
                ? glm::mix(axis, UIColor{ 1.0f, 1.0f, 1.0f, 1.0f }, 0.22f)
                : axis;
            drawList.AddRoundedRect(
                { b.Min.x + inset, b.Min.y + inset },
                { b.Min.x + tagW, b.Max.y - inset },
                pillColor,
                { std::max(0.0f, style.CornerRadius.TopLeft - inset), 0.0f, 0.0f, std::max(0.0f, style.CornerRadius.BottomLeft - inset) }
            );
            drawList.AddText(
                Prefix, nullptr,
                { b.Min.x + inset * 0.5f + (tagW - pSize.x) * 0.5f, b.Min.y + (b.Height() - pSize.y) * 0.5f },
                prefixFontSize,
                { 1.0f, 1.0f, 1.0f, 1.0f }
            );
            tagRight = b.Min.x + tagW;
        }
        float textLeft = TextLeft();

        if (Stripe.a > 0.0f && Prefix.empty())
            drawList.AddRoundedRect({ b.Min.x + 1.0f, b.Min.y + 1.0f }, { b.Min.x + 4.0f, b.Max.y - 1.0f }, Stripe, { radii.x, 0.0f, 0.0f, radii.w });

        // The slider in the field: its background filled up to the value.
        if (ShowFill && HasRange() && !m_Editing)
        {
            const float t = std::clamp((Value - Min) / (Max - Min), 0.0f, 1.0f);
            const bool tag = tagRight > b.Min.x; // (a full-height prefix tag: the fill starts after it, square)
            const float left = tagRight + (tag ? 0.0f : 1.0f);
            const float right = left + (b.Max.x - 1.0f - left) * t;
            if (right > left + 0.5f)
            {
                const bool lit = m_Scrubbing || HasState(GetState(), UIState::Hovered);
                const bool full = t > 0.995f;
                // "SliderFill" / "SliderFillHover": the filled part (a see-through accent without them).
                const UIColor fill = lit ? theme.GetToken("SliderFillHover", { accent.r, accent.g, accent.b, 0.50f })
                                         : theme.GetToken("SliderFill", { accent.r, accent.g, accent.b, 0.36f });
                drawList.AddRoundedRect(
                    { left, b.Min.y + 1.0f }, { right, b.Max.y - 1.0f },
                    fill,
                    { tag ? 0.0f : radii.x, full ? radii.y : 0.0f, full ? radii.z : 0.0f, tag ? 0.0f : radii.w });
                // The value's edge, so the end of the fill reads as a handle ("SliderEdge": a theme without one gets the accent; a
                // see-through one draws none -- the flat slider field, where the fill alone shows the value).
                const UIColor edge = theme.GetToken("SliderEdge", { accent.r, accent.g, accent.b, lit ? 1.0f : 0.85f });
                if (!full && edge.a > 0.0f)
                    drawList.AddRoundedRect({ right - 1.5f, b.Min.y + 2.0f }, { right, b.Max.y - 2.0f }, edge);
            }
        }

        // While typing: the theme's focus edge ("FocusEdge", as a text field's; the accent in a theme without one).
        if (m_Editing)
            drawList.AddRoundedRect(b.Min, b.Max, { 0.0f, 0.0f, 0.0f, 0.0f }, radii, 1.0f, theme.GetToken("FocusEdge", accent));

        float suffixRoom = 0.0f;
        if (!Suffix.empty() && !m_Editing)
        {
            // The unit at the right in the theme's faint text; the number is clipped before it.
            const float size = std::max(10.0f, TextSize() - 2.0f);
            const UIVec2 ts = UILabel::MeasureText(Suffix, nullptr, size);
            const float right = b.Max.x - GetResolvedStyle().Padding.Right;
            drawList.AddText(Suffix, nullptr, { right - ts.x, b.Min.y + (b.Height() - ts.y) * 0.5f }, size,
                             theme.GetToken("TextFaint", theme.GetToken("TextMuted", { 0.5f, 0.52f, 0.58f, 1.0f })));
            suffixRoom = ts.x + 10.0f + GetResolvedStyle().Padding.Right - 2.0f;
        }
        drawList.PushClipRect({ textLeft - 2.0f, b.Min.y + 1.0f }, { b.Max.x - 2.0f - suffixRoom, b.Max.y - 1.0f }, radii);

        std::string display = m_Editing ? m_EditText : DisplayText();
        if (!m_Editing)
        {
            // Too wide for the field (a narrow inspector): fewer decimals until it fits -- 123.456 -> 123.46 -> 123.5 -> 123 --
            // so the whole number stays readable; typing into the field shows every digit.
            const float available = (b.Max.x - 2.0f - suffixRoom) - textLeft;
            const size_t dot = display.find('.');
            if (dot != std::string::npos && display.find_first_of("eE") == std::string::npos &&
                UILabel::MeasureText(display, nullptr, TextSize()).x > available)
            {
                for (int decimals = static_cast<int>(display.size() - dot - 1) - 1; decimals >= 0; --decimals)
                {
                    std::string shorter = std::vformat("{:." + std::to_string(decimals) + "f}", std::make_format_args(Value));
                    if (shorter == "-0" || shorter == "-0.0")
                        shorter.erase(0, 1);
                    display = std::move(shorter);
                    if (UILabel::MeasureText(display, nullptr, TextSize()).x <= available)
                        break;
                }
            }
        }
        textLeft = ValueOrigin(display, b.Max.x - 2.0f - suffixRoom);
        const UIVec2 textSize = UILabel::MeasureText(display, nullptr, TextSize());
        const float textY = b.Min.y + (b.Height() - textSize.y) * 0.5f;

        if (m_Editing && m_SelectAll && !display.empty())
        {
            drawList.AddRoundedRect(
                { textLeft - 2.0f, b.Min.y + 3.0f },
                { textLeft + textSize.x + 2.0f, b.Max.y - 3.0f },
                theme.GetToken("TextSelection", { accent.r, accent.g, accent.b, 0.35f }),
                glm::vec4(2.0f)
            );
        }

        drawList.AddText(display, nullptr, { textLeft, textY }, TextSize(), style.TextColor);

        if (m_Editing && std::fmod(m_BlinkTimer, 1.0f) < 0.55f)
        {
            const size_t clampedCursor = std::min(m_Cursor, m_EditText.size());
            const float caretOffset = UILabel::MeasureText(std::string_view(m_EditText).substr(0, clampedCursor), nullptr, TextSize()).x;
            const float caretX = textLeft + caretOffset;
            drawList.AddRoundedRect(
                { caretX, b.Min.y + 4.0f },
                { caretX + 1.5f, b.Max.y - 4.0f },
                accent
            );
        }

        drawList.PopClipRect();
    }

    void UIDragScalar::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        const bool caretVisible = m_Editing && std::fmod(m_BlinkTimer, 1.0f) < 0.55f;
        h(Mixed, Value, Speed, Min, Max, Step, ShowFill, FontSize, Stripe, Prefix, PrefixColor, PrefixColorToken, DefaultValue, ResetOnPrefixClick, Format, TrimZeros, Suffix);
        h(m_HoverPrefix, m_Pressed, m_Scrubbing, m_PressX, m_ScrubValue, m_Editing, m_SelectAll, m_EditText, m_Cursor, caretVisible);
    }
}

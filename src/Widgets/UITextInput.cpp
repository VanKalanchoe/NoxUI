#include "NoxUI/Widgets/UITextInput.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Core/UIUtf8.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    UITextInput::UITextInput(std::string text, std::string placeholder)
        : Text(std::move(text)), Placeholder(std::move(placeholder)), m_Cursor(Text.size()), m_SelectionAnchor(Text.size())
    {
        StyleClass = "TextInput";
        DrawBackground = true;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;
        ClipChildren = true;
    }

    void UITextInput::SelectAll()
    {
        m_SelectionAnchor = 0;
        m_Cursor = Text.size();
        m_BlinkTimer = 0.0f;
        EnsureCaretVisible();
    }

    std::string UITextInput::GetSelectedText() const
    {
        const size_t a = std::min(m_SelectionAnchor, Text.size());
        const size_t b = std::min(m_Cursor, Text.size());
        if (a == b)
            return {};
        const size_t lo = std::min(a, b);
        const size_t hi = std::max(a, b);
        return Text.substr(lo, hi - lo);
    }

    void UITextInput::DeleteSelection()
    {
        const size_t a = std::min(m_SelectionAnchor, Text.size());
        const size_t b = std::min(m_Cursor, Text.size());
        if (a == b)
            return;
        const size_t lo = std::min(a, b);
        const size_t hi = std::max(a, b);
        Text.erase(lo, hi - lo);
        m_Cursor = lo;
        m_SelectionAnchor = lo;
    }

    size_t UITextInput::HitTestCursor(float screenX) const
    {
        const UIStyleBox& style = GetResolvedStyle();
        const float localX = screenX - (GetBounds().Min.x + style.Padding.Left) + m_ScrollX;
        if (localX <= 0.0f || Text.empty())
            return 0;

        size_t best = Text.size();
        float prevW = 0.0f;
        for (size_t i = 0; i < Text.size();)
        {
            const size_t next = NextUtf8Char(Text, i);
            const float w = UILabel::MeasureText(std::string_view(Text).substr(0, next), nullptr, style.FontSize).x;
            if (w >= localX)
            {
                best = (localX - prevW < w - localX) ? i : next;
                break;
            }
            prevW = w;
            i = next;
        }
        return best;
    }

    void UITextInput::EnsureCaretVisible()
    {
        const UIStyleBox& style = GetResolvedStyle();
        const float availW = std::max(0.0f, GetBounds().Width() - style.Padding.Horizontal() - 4.0f - SuffixWidth(style));
        if (availW <= 1.0f)
        {
            m_ScrollX = 0.0f;
            return;
        }
        const size_t clamped = std::min(m_Cursor, Text.size());
        const float caretX = UILabel::MeasureText(std::string_view(Text).substr(0, clamped), nullptr, style.FontSize).x;
        const float totalW = UILabel::MeasureText(Text, nullptr, style.FontSize).x;
        if (totalW <= availW)
        {
            m_ScrollX = 0.0f;
            return;
        }
        if (caretX - m_ScrollX > availW)
            m_ScrollX = caretX - availW;
        else if (caretX - m_ScrollX < 0.0f)
            m_ScrollX = caretX;
        m_ScrollX = std::clamp(m_ScrollX, 0.0f, std::max(0.0f, totalW - availW));
    }

    void UITextInput::OnUpdate(float dt)
    {
        if (HasState(GetState(), UIState::Focused))
            m_BlinkTimer += dt;
        else
        {
            m_SelectionAnchor = m_Cursor;
            m_DraggingSelection = false;
            m_WasFocusedOnPress = false;
        }
    }

    bool UITextInput::OnPointerDown(const UIPointerEvent& e)
    {
        if (e.Button == 1 && IsEnabled())
        {
            if (UIContext* ctx = UIContext::GetCurrent())
                ctx->CancelPendingDrag();
            m_BlinkTimer = 0.0f;
            const uint64_t now = GetTimeMs();
            const bool doubleClick = (now - m_LastClickTicks) < 350;
            m_LastClickTicks = now;
            const bool shiftHeld = (e.Modifiers & UIMod::Shift) != 0;
            const bool ctrlHeld = (e.Modifiers & UIMod::Ctrl) != 0;

            if ((doubleClick || ctrlHeld || (!m_WasFocusedOnPress && !shiftHeld)) && !Text.empty())
            {
                m_WasFocusedOnPress = true;
                SelectAll();
                m_DraggingSelection = false;
                return true;
            }

            m_WasFocusedOnPress = true;
            const size_t pos = HitTestCursor(e.Position.x);
            m_Cursor = pos;
            if (!shiftHeld)
                m_SelectionAnchor = pos;
            m_DraggingSelection = true;
            EnsureCaretVisible();
            return true;
        }
        return UIElement::OnPointerDown(e);
    }

    bool UITextInput::OnPointerMove(const UIPointerEvent& e)
    {
        if (m_DraggingSelection && IsEnabled())
        {
            m_Cursor = HitTestCursor(e.Position.x);
            m_BlinkTimer = 0.0f;
            EnsureCaretVisible();
            return true;
        }
        return UIElement::OnPointerMove(e);
    }

    bool UITextInput::OnPointerUp(const UIPointerEvent& e)
    {
        if (e.Button == 1 && m_DraggingSelection)
        {
            m_DraggingSelection = false;
            return true;
        }
        return UIElement::OnPointerUp(e);
    }

    bool UITextInput::OnKeyDown(const UIKeyEvent& e)
    {
        if (!IsEnabled())
            return false;

        m_Cursor = std::min(m_Cursor, Text.size());
        m_SelectionAnchor = std::min(m_SelectionAnchor, Text.size());
        m_BlinkTimer = 0.0f;

        const UIKey key = static_cast<UIKey>(e.KeyCode);
        const bool ctrl = (e.Modifiers & UIMod::Ctrl) != 0;
        const bool shift = (e.Modifiers & UIMod::Shift) != 0;

        if (ctrl)
        {
            if (key == UIKey::A)
            {
                SelectAll();
                return true;
            }
            if (key == UIKey::C)
            {
                const std::string copy = HasSelection() ? GetSelectedText() : Text;
                if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().SetClipboardText && !copy.empty())
                    ctx->GetPlatformCallbacks().SetClipboardText(copy);
                return true;
            }
            if (key == UIKey::X)
            {
                const std::string cut = HasSelection() ? GetSelectedText() : Text;
                if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().SetClipboardText && !cut.empty())
                    ctx->GetPlatformCallbacks().SetClipboardText(cut);
                if (!ReadOnly && !cut.empty())
                {
                    if (HasSelection())
                        DeleteSelection();
                    else
                    {
                        Text.clear();
                        m_Cursor = 0;
                        m_SelectionAnchor = 0;
                    }
                    EnsureCaretVisible();
                    if (OnChanged) OnChanged(Text);
                }
                return true;
            }
            if (key == UIKey::V)
            {
                if (!ReadOnly)
                {
                    if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().GetClipboardText)
                    {
                        std::string clip = ctx->GetPlatformCallbacks().GetClipboardText();
                        std::erase_if(clip, [](char c) { return c == '\r' || c == '\n'; });
                        if (!clip.empty())
                        {
                            DeleteSelection();
                            m_Cursor = std::min(m_Cursor, Text.size());
                            Text.insert(m_Cursor, clip);
                            m_Cursor += clip.size();
                            m_SelectionAnchor = m_Cursor;
                            EnsureCaretVisible();
                            if (OnChanged) OnChanged(Text);
                        }
                    }
                }
                return true;
            }
        }

        switch (key)
        {
        case UIKey::Left:
            if (!shift && HasSelection())
                m_Cursor = std::min(m_Cursor, m_SelectionAnchor);
            else
                m_Cursor = ctrl ? PrevUtf8Word(Text, m_Cursor) : PrevUtf8Char(Text, m_Cursor);
            if (!shift)
                m_SelectionAnchor = m_Cursor;
            EnsureCaretVisible();
            return true;
        case UIKey::Right:
            if (!shift && HasSelection())
                m_Cursor = std::max(m_Cursor, m_SelectionAnchor);
            else
                m_Cursor = ctrl ? NextUtf8Word(Text, m_Cursor) : NextUtf8Char(Text, m_Cursor);
            if (!shift)
                m_SelectionAnchor = m_Cursor;
            EnsureCaretVisible();
            return true;
        case UIKey::Home:
            m_Cursor = 0;
            if (!shift)
                m_SelectionAnchor = m_Cursor;
            EnsureCaretVisible();
            return true;
        case UIKey::End:
            m_Cursor = Text.size();
            if (!shift)
                m_SelectionAnchor = m_Cursor;
            EnsureCaretVisible();
            return true;
        case UIKey::Backspace:
            if (!ReadOnly)
            {
                if (HasSelection())
                {
                    DeleteSelection();
                    EnsureCaretVisible();
                    if (OnChanged) OnChanged(Text);
                }
                else if (m_Cursor > 0)
                {
                    const size_t prev = ctrl ? PrevUtf8Word(Text, m_Cursor) : PrevUtf8Char(Text, m_Cursor);
                    Text.erase(prev, m_Cursor - prev);
                    m_Cursor = prev;
                    m_SelectionAnchor = prev;
                    EnsureCaretVisible();
                    if (OnChanged) OnChanged(Text);
                }
            }
            return true;
        case UIKey::Delete:
            if (!ReadOnly)
            {
                if (HasSelection())
                {
                    DeleteSelection();
                    EnsureCaretVisible();
                    if (OnChanged) OnChanged(Text);
                }
                else if (m_Cursor < Text.size())
                {
                    const size_t next = ctrl ? NextUtf8Word(Text, m_Cursor) : NextUtf8Char(Text, m_Cursor);
                    Text.erase(m_Cursor, next - m_Cursor);
                    EnsureCaretVisible();
                    if (OnChanged) OnChanged(Text);
                }
            }
            return true;
        case UIKey::Return:
        case UIKey::KeypadEnter:
            if (OnSubmit) OnSubmit(Text);
            return true;
        default:
            return false;
        }
    }

    bool UITextInput::OnTextInput(std::string_view text)
    {
        if (!IsEnabled() || ReadOnly || text.empty())
            return false;

        DeleteSelection();
        m_Cursor = std::min(m_Cursor, Text.size());
        Text.insert(m_Cursor, text);
        m_Cursor += text.size();
        m_SelectionAnchor = m_Cursor;
        m_BlinkTimer = 0.0f;
        EnsureCaretVisible();
        if (OnChanged)
            OnChanged(Text);
        return true;
    }

    UIVec2 UITextInput::ComputeDesiredSize()
    {
        const UIStyleBox& style = GetResolvedStyle();
        return { 160.0f, std::max(28.0f, style.FontSize + style.Padding.Vertical()) };
    }

    float UITextInput::SuffixWidth(const UIStyleBox& style) const
    {
        if (Suffix.empty())
            return 0.0f;
        const float size = std::max(10.0f, style.FontSize - 2.0f);
        const float w = UILabel::MeasureText(Suffix, nullptr, size).x + (SuffixBoxed ? 14.0f : 0.0f);
        return w + 10.0f;
    }

    void UITextInput::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);

        const UIStyleBox& style = GetResolvedStyle();
        const UIRect& b = GetBounds();
        const float textX = b.Min.x + style.Padding.Left - m_ScrollX;
        const float suffixW = SuffixWidth(style);

        if (suffixW > 0.0f)
        {
            // The suffix at the right, in the theme's faint text ("TextFaint"); boxed: a 1 px edge in "SuffixEdge".
            const float size = std::max(10.0f, style.FontSize - 2.0f);
            const UIVec2 ts = UILabel::MeasureText(Suffix, nullptr, size);
            const float right = b.Max.x - style.Padding.Right;
            const float left = right - (suffixW - 10.0f);
            const UIColor faint = theme.GetToken("TextFaint", theme.GetToken("TextMuted", { 0.5f, 0.52f, 0.58f, 1.0f }));
            if (SuffixBoxed)
            {
                const float h = std::min(b.Height() - 12.0f, ts.y + 6.0f);
                const float top = b.Min.y + (b.Height() - h) * 0.5f;
                drawList.AddRoundedRect({ left, top }, { right, top + h }, { 0.0f, 0.0f, 0.0f, 0.0f }, glm::vec4(5.0f), 1.0f,
                                        theme.GetToken("SuffixEdge", theme.GetToken("Border", { 0.2f, 0.2f, 0.24f, 1.0f })));
                drawList.AddText(Suffix, nullptr, { left + 7.0f, b.Min.y + (b.Height() - ts.y) * 0.5f }, size, faint);
            }
            else
                drawList.AddText(Suffix, nullptr, { right - ts.x, b.Min.y + (b.Height() - ts.y) * 0.5f }, size, faint);
        }

        drawList.PushClipRect(b.Min + UIVec2(2.0f, 2.0f), UIVec2(b.Max.x - 2.0f - suffixW, b.Max.y - 2.0f), style.CornerRadius.ToVec4());

        if (Text.empty() && !Placeholder.empty())
        {
            const UIVec2 size = UILabel::MeasureText(Placeholder, nullptr, style.FontSize);
            const float y = b.Min.y + (b.Height() - size.y) * 0.5f;
            const UIColor muted = theme.GetToken("TextMuted", { 0.62f, 0.67f, 0.76f, 0.8f });
            drawList.AddText(Placeholder, nullptr, { b.Min.x + style.Padding.Left, y }, style.FontSize, muted);
        }
        else if (!Text.empty())
        {
            const UIVec2 size = UILabel::MeasureText(Text, nullptr, style.FontSize);
            const float y = b.Min.y + (b.Height() - size.y) * 0.5f;
            if (HasSelection() && HasState(GetState(), UIState::Focused))
            {
                const size_t lo = std::min(std::min(m_SelectionAnchor, m_Cursor), Text.size());
                const size_t hi = std::min(std::max(m_SelectionAnchor, m_Cursor), Text.size());
                const float x0 = textX + UILabel::MeasureText(std::string_view(Text).substr(0, lo), nullptr, style.FontSize).x;
                const float x1 = textX + UILabel::MeasureText(std::string_view(Text).substr(0, hi), nullptr, style.FontSize).x;
                const UIColor accent = theme.GetToken("Accent", { 0.24f, 0.56f, 0.96f, 1.0f });
                drawList.AddRoundedRect(
                    { x0 - 1.0f, b.Min.y + 4.0f },
                    { x1 + 1.0f, b.Max.y - 4.0f },
                    theme.GetToken("TextSelection", { accent.r, accent.g, accent.b, 0.35f }),
                    glm::vec4(2.0f)
                );
            }
            drawList.AddText(Text, nullptr, { textX, y }, style.FontSize, style.TextColor);
        }

        if (HasState(GetState(), UIState::Focused) && !ReadOnly && std::fmod(m_BlinkTimer, 1.0f) < 0.55f)
        {
            const size_t clampedCursor = std::min(m_Cursor, Text.size());
            const float caretOffset = UILabel::MeasureText(std::string_view(Text).substr(0, clampedCursor), nullptr, style.FontSize).x;
            const float caretX = textX + caretOffset;
            const float caretTop = b.Min.y + 5.0f;
            const float caretBot = b.Max.y - 5.0f;
            const UIColor accent = theme.GetToken("Accent", { 0.24f, 0.56f, 0.96f, 1.0f });
            drawList.AddRoundedRect({ caretX, caretTop }, { caretX + 1.5f, caretBot }, accent);
        }

        drawList.PopClipRect();
    }

    void UITextInput::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        const bool caretVisible = HasState(GetState(), UIState::Focused) && !ReadOnly && std::fmod(m_BlinkTimer, 1.0f) < 0.55f;
        h(Text, Placeholder, ReadOnly, Suffix, SuffixBoxed, m_Cursor, m_SelectionAnchor, m_DraggingSelection, m_WasFocusedOnPress, m_ScrollX, caretVisible, m_LastClickTicks);
    }
}

#include "NoxUI/Widgets/UITextInput.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Core/UIPlatform.h"
#include "NoxUI/Rendering/UIFont.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Widgets/UILabel.h"

namespace NoxUI
{
    UITextInput::UITextInput(std::string text, std::string placeholder)
        : Text(std::move(text)), Placeholder(std::move(placeholder)), m_Cursor(Text.size())
    {
        StyleClass = "TextInput";
        DrawBackground = true;
        HitTestMode = UIHitTestMode::Self;
        Focusable = true;
        ClipChildren = true;
    }

    void UITextInput::SelectAll()
    {
        m_SelectAll = !Text.empty();
        m_Cursor = Text.size();
        m_BlinkTimer = 0.0f;
    }

    void UITextInput::OnUpdate(float dt)
    {
        if (HasState(GetState(), UIState::Focused))
            m_BlinkTimer += dt;
        else
        {
            m_SelectAll = false;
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
            const bool modClick = (e.Modifiers & (UIMod::Shift | UIMod::Ctrl)) != 0;

            // ImGui-style: double-click, modifier-click, or clicking to focus for the first time selects all text
            // so typing immediately replaces it (a second click places the caret at the exact character).
            if ((doubleClick || modClick || !m_WasFocusedOnPress) && !Text.empty())
            {
                m_WasFocusedOnPress = true;
                m_SelectAll = true;
                m_Cursor = Text.size();
                return true;
            }

            m_SelectAll = false;
            const UIStyleBox& style = GetResolvedStyle();
            const float localX = e.Position.x - (GetBounds().Min.x + style.Padding.Left);
            m_Cursor = Text.size();
            for (size_t i = 0; i <= Text.size(); ++i)
            {
                const float w = UILabel::MeasureText(std::string_view(Text).substr(0, i), nullptr, style.FontSize).x;
                if (w >= localX)
                {
                    m_Cursor = i;
                    break;
                }
            }
            return true;
        }
        return UIElement::OnPointerDown(e);
    }

    bool UITextInput::OnKeyDown(const UIKeyEvent& e)
    {
        if (!IsEnabled())
            return false;

        m_Cursor = std::min(m_Cursor, Text.size());
        m_BlinkTimer = 0.0f;

        const UIKey key = static_cast<UIKey>(e.KeyCode);
        if ((e.Modifiers & UIMod::Ctrl) != 0)
        {
            if (key == UIKey::A)
            {
                m_SelectAll = !Text.empty();
                m_Cursor = Text.size();
                return true;
            }
            if (key == UIKey::C)
            {
                if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().SetClipboardText && !Text.empty())
                    ctx->GetPlatformCallbacks().SetClipboardText(Text);
                return true;
            }
            if (key == UIKey::X)
            {
                if (UIContext* ctx = UIContext::GetCurrent(); ctx && ctx->GetPlatformCallbacks().SetClipboardText && !Text.empty())
                    ctx->GetPlatformCallbacks().SetClipboardText(Text);
                if (!ReadOnly && !Text.empty())
                {
                    Text.clear();
                    m_Cursor = 0;
                    m_SelectAll = false;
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
                            if (m_SelectAll)
                            {
                                Text.clear();
                                m_Cursor = 0;
                                m_SelectAll = false;
                            }
                            m_Cursor = std::min(m_Cursor, Text.size());
                            Text.insert(m_Cursor, clip);
                            m_Cursor += clip.size();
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
            if (m_SelectAll) { m_Cursor = 0; m_SelectAll = false; }
            else if (m_Cursor > 0) --m_Cursor;
            return true;
        case UIKey::Right:
            if (m_SelectAll) { m_Cursor = Text.size(); m_SelectAll = false; }
            else if (m_Cursor < Text.size()) ++m_Cursor;
            return true;
        case UIKey::Home:
            m_SelectAll = false;
            m_Cursor = 0;
            return true;
        case UIKey::End:
            m_SelectAll = false;
            m_Cursor = Text.size();
            return true;
        case UIKey::Backspace:
            if (!ReadOnly)
            {
                if (m_SelectAll)
                {
                    Text.clear();
                    m_Cursor = 0;
                    m_SelectAll = false;
                    if (OnChanged) OnChanged(Text);
                }
                else if (m_Cursor > 0)
                {
                    Text.erase(m_Cursor - 1, 1);
                    --m_Cursor;
                    if (OnChanged) OnChanged(Text);
                }
            }
            return true;
        case UIKey::Delete:
            if (!ReadOnly)
            {
                if (m_SelectAll)
                {
                    Text.clear();
                    m_Cursor = 0;
                    m_SelectAll = false;
                    if (OnChanged) OnChanged(Text);
                }
                else if (m_Cursor < Text.size())
                {
                    Text.erase(m_Cursor, 1);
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

        if (m_SelectAll)
        {
            Text.clear();
            m_Cursor = 0;
            m_SelectAll = false;
        }
        m_Cursor = std::min(m_Cursor, Text.size());
        Text.insert(m_Cursor, text);
        m_Cursor += text.size();
        m_BlinkTimer = 0.0f;
        if (OnChanged)
            OnChanged(Text);
        return true;
    }

    UIVec2 UITextInput::ComputeDesiredSize()
    {
        const UIStyleBox& style = GetResolvedStyle();
        return { 160.0f, std::max(28.0f, style.FontSize + style.Padding.Vertical()) };
    }

    void UITextInput::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);

        const UIStyleBox& style = GetResolvedStyle();
        const UIRect& b = GetBounds();
        const float textX = b.Min.x + style.Padding.Left;

        drawList.PushClipRect(b.Min + UIVec2(2.0f, 2.0f), b.Max - UIVec2(2.0f, 2.0f), style.CornerRadius.ToVec4());

        if (Text.empty() && !Placeholder.empty())
        {
            const UIVec2 size = UILabel::MeasureText(Placeholder, nullptr, style.FontSize);
            const float y = b.Min.y + (b.Height() - size.y) * 0.5f;
            const UIColor muted = theme.GetToken("TextMuted", { 0.62f, 0.67f, 0.76f, 0.8f });
            drawList.AddText(Placeholder, nullptr, { textX, y }, style.FontSize, muted);
        }
        else if (!Text.empty())
        {
            const UIVec2 size = UILabel::MeasureText(Text, nullptr, style.FontSize);
            const float y = b.Min.y + (b.Height() - size.y) * 0.5f;
            if (m_SelectAll && HasState(GetState(), UIState::Focused))
            {
                const UIColor accent = theme.GetToken("Accent", { 0.24f, 0.56f, 0.96f, 1.0f });
                drawList.AddRoundedRect(
                    { textX - 2.0f, b.Min.y + 4.0f },
                    { textX + size.x + 2.0f, b.Max.y - 4.0f },
                    { accent.r, accent.g, accent.b, 0.35f },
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
        h(Text, Placeholder, ReadOnly, m_Cursor, m_SelectAll, m_WasFocusedOnPress, caretVisible, m_LastClickTicks);
    }
}

#include "NoxUI/Widgets/UILabel.h"

#include <algorithm>

#include "NoxUI/Rendering/UIFont.h"
#include "Rendering/UIMSDFData.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Core/UIUtf8.h"

namespace NoxUI
{
    UILabel::UILabel(std::string text, float fontSize)
        : Text(std::move(text)), FontSizeOverride(fontSize)
    {
        StyleClass = "Label";
        HitTestMode = UIHitTestMode::PassThrough;
        DrawBackground = false;
    }

    UILabel::~UILabel() = default;

    namespace
    {
        // The width MeasureText gives one line without newlines, before it is cast to float: the sum of its characters' advances. Word
        // wrap adds these per token (the sum of the parts is the whole: no kerning in measuring), and casts at the comparison, as
        // MeasureText does -- so it breaks lines exactly where measuring each joined candidate did.
        double LineAdvanceSum(std::string_view text, const Ref<UIFont>& fontAsset, float fontSize, double& outScale, bool& outFallback)
        {
            Ref<UIFont> font = fontAsset ? fontAsset : UIFont::GetDefault();
            outFallback = !font || !font->IsValid() || !font->GetMSDFData();
            if (outFallback)
                return static_cast<double>(text.size());
            const UIMSDFData& msdf = *font->GetMSDFData();
            const auto& metrics = msdf.FontGeometry.getMetrics();
            outScale = static_cast<double>(fontSize) / (metrics.ascenderY - metrics.descenderY);
            double width = 0.0;
            // (UTF-8 decoded as the draw list draws it: a "\xC2\xB0" degree sign is one glyph, not two bytes' fallbacks)
            for (size_t i = 0; i < text.size();)
            {
                const uint32_t c = DecodeUtf8(text, i);
                if (c == '\r')
                    continue;
                if (c == ' ')
                    width += msdf.SpaceAdvance * outScale;
                else if (c == '\t')
                    width += 4.0 * msdf.SpaceAdvance * outScale;
                else if (const auto* glyph = msdf.GlyphCodepoint(c))
                    width += glyph->getAdvance() * outScale;
            }
            return width;
        }
    }

    UIVec2 UILabel::MeasureText(std::string_view text, const Ref<UIFont>& fontAsset, float fontSize)
    {
        if (text.empty())
            return { 0.0f, fontSize };

        Ref<UIFont> font = fontAsset ? fontAsset : UIFont::GetDefault();
        if (!font || !font->IsValid() || !font->GetMSDFData())
        {
            // (no font, e.g. headless: characters * size * 0.55 per line, one size per line -- wrapped text is still taller)
            size_t longest = 0, current = 0;
            int lines = 1;
            for (const char c : text)
            {
                if (c == '\r')
                    continue;
                if (c == '\n')
                {
                    longest = std::max(longest, current);
                    current = 0;
                    ++lines;
                    continue;
                }
                ++current;
            }
            longest = std::max(longest, current);
            return { static_cast<float>(longest) * fontSize * 0.55f, static_cast<float>(lines) * fontSize };
        }

        const UIMSDFData& msdf = *font->GetMSDFData();
        const auto& metrics = msdf.FontGeometry.getMetrics();
        const double scale = static_cast<double>(fontSize) / (metrics.ascenderY - metrics.descenderY);
        const double spaceAdv = msdf.SpaceAdvance;

        double maxW = 0.0;
        double lineW = 0.0;
        int lines = 1;
        for (size_t i = 0; i < text.size();)
        {
            const uint32_t c = DecodeUtf8(text, i); // (one glyph per character, as drawn)
            if (c == '\r')
                continue;
            if (c == '\n')
            {
                maxW = std::max(maxW, lineW);
                lineW = 0.0;
                ++lines;
                continue;
            }
            if (c == ' ')
            {
                lineW += spaceAdv * scale;
                continue;
            }
            if (c == '\t')
            {
                lineW += 4.0 * spaceAdv * scale;
                continue;
            }
            if (const auto* glyph = msdf.GlyphCodepoint(c)) // ('?' for a character the font lacks)
                lineW += glyph->getAdvance() * scale;
        }
        maxW = std::max(maxW, lineW);
        const double totalH = static_cast<double>(lines) * metrics.lineHeight * scale;
        return { static_cast<float>(maxW), static_cast<float>(totalH) };
    }

    std::string UILabel::WrapText(std::string_view text, const Ref<UIFont>& fontAsset, float fontSize, float maxWidth)
    {
        if (text.empty() || maxWidth <= 1.0f)
            return std::string(text);

        std::string result;
        result.reserve(text.size() + 16);

        size_t pos = 0;
        while (pos < text.size())
        {
            size_t lineEnd = text.find('\n', pos);
            const bool hasNewline = (lineEnd != std::string_view::npos);
            if (!hasNewline)
                lineEnd = text.size();

            std::string_view line = text.substr(pos, lineEnd - pos);
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);

            std::string current;
            double currentWidth = 0.0; // (current's advance sum, LineAdvanceSum: a candidate's is current's + the token's)
            size_t wordStart = 0;
            while (wordStart < line.size())
            {
                const bool isSpace = (line[wordStart] == ' ' || line[wordStart] == '\t');
                size_t tokenEnd = wordStart + 1;
                if (!isSpace)
                {
                    while (tokenEnd < line.size() && line[tokenEnd] != ' ' && line[tokenEnd] != '\t')
                        ++tokenEnd;
                }
                else
                {
                    while (tokenEnd < line.size() && (line[tokenEnd] == ' ' || line[tokenEnd] == '\t'))
                        ++tokenEnd;
                }

                std::string_view token = line.substr(wordStart, tokenEnd - wordStart);
                double scale = 0.0;
                bool fallback = false;
                const double tokenWidth = LineAdvanceSum(token, fontAsset, fontSize, scale, fallback);
                if (current.empty())
                {
                    if (!isSpace)
                    {
                        current.assign(token);
                        currentWidth = tokenWidth;
                    }
                }
                else
                {
                    // (fallback without a font: MeasureText's width is characters * size * 0.55, computed in float)
                    const float candidateWidth = fallback ? static_cast<float>(currentWidth + tokenWidth) * fontSize * 0.55f
                                                          : static_cast<float>(currentWidth + tokenWidth);
                    if (candidateWidth <= maxWidth)
                    {
                        current.append(token);
                        currentWidth += tokenWidth;
                    }
                    else
                    {
                        if (!result.empty() && result.back() != '\n')
                            result.push_back('\n');
                        result.append(current);
                        if (isSpace)
                        {
                            current.clear();
                            currentWidth = 0.0;
                        }
                        else
                        {
                            current.assign(token);
                            currentWidth = tokenWidth;
                        }
                    }
                }
                wordStart = tokenEnd;
            }

            if (!current.empty())
            {
                if (!result.empty() && result.back() != '\n')
                    result.push_back('\n');
                result.append(current);
            }
            if (hasNewline)
                result.push_back('\n');
            pos = lineEnd + 1;
        }
        return result;
    }

    std::string UILabel::ElideText(std::string_view text, const Ref<UIFont>& fontAsset, float fontSize, float maxWidth, UITextElide mode)
    {
        if (mode == UITextElide::None || text.empty() || text.find('\n') != std::string_view::npos)
            return std::string(text);
        if (MeasureText(text, fontAsset, fontSize).x <= maxWidth + 0.5f)
            return std::string(text);

        static constexpr std::string_view kDots = "...";
        if (MeasureText(kDots, fontAsset, fontSize).x > maxWidth)
            return {}; // not even the dots fit: nothing is better than text outside the bounds

        // The most characters that still fit with the dots, by bisection (the width grows with the count).
        auto build = [&](size_t kept)
        {
            std::string out;
            out.reserve(kept + kDots.size());
            if (mode == UITextElide::Middle)
            {
                const size_t tail = kept / 2;
                const size_t head = kept - tail;
                out.append(text.substr(0, head));
                out.append(kDots);
                out.append(text.substr(text.size() - tail));
            }
            else
            {
                out.append(text.substr(0, kept));
                // No blank before the dots.
                while (!out.empty() && out.back() == ' ')
                    out.pop_back();
                out.append(kDots);
            }
            return out;
        };

        size_t low = 0;
        size_t high = text.size() - 1;
        while (low < high)
        {
            const size_t mid = (low + high + 1) / 2;
            if (MeasureText(build(mid), fontAsset, fontSize).x <= maxWidth + 0.5f)
                low = mid;
            else
                high = mid - 1;
        }
        return build(low);
    }

    const UILabel::WrapCache& UILabel::GetWrapped(float width, float fontSize)
    {
        // Layout asks a wrapped label for its height several times a frame (each parent measures, then arranges) and paint wraps it
        // again: the editor-widgets demo wrapped ~550 times a frame. The last result is kept while text, width, size and font stay.
        WrapCache& cache = m_WrapCache;
        const Ref<UIFont> resolvedFont = FontAsset ? FontAsset : (!GetFontName().empty() ? UIFont::GetFont(GetFontName()) : UIFont::GetDefault());
        const UIFont* font = resolvedFont.get(); // (the font it is measured with)
        if (!cache.Valid || cache.Width != width || cache.FontSize != fontSize || cache.Font != font || cache.Source != Text)
        {
            cache.Source = Text;
            cache.Width = width;
            cache.FontSize = fontSize;
            cache.Font = font;
            cache.Text = WrapText(Text, resolvedFont, fontSize, width);
            cache.Height = MeasureText(cache.Text, resolvedFont, fontSize).y;
            cache.Valid = true;
        }
        return cache;
    }

    float UILabel::ComputeHeightForWidth(float width)
    {
        if (HeightMode == UISizeMode::Fixed)
            return FixedSize.y;
        const float fontSize = FontSizeOverride > 0.0f ? FontSizeOverride : GetResolvedStyle().FontSize;
        const Ref<UIFont> resolvedFont = FontAsset ? FontAsset : (!GetFontName().empty() ? UIFont::GetFont(GetFontName()) : Ref<UIFont>{});
        const float innerW = std::max(0.0f, width - Padding.Horizontal());
        if (WordWrap && innerW > 1.0f && !Text.empty())
            return GetWrapped(innerW, fontSize).Height + Padding.Vertical();
        return MeasureText(Text, resolvedFont, fontSize).y + Padding.Vertical();
    }

    UIVec2 UILabel::ComputeDesiredSize()
    {
        const float fontSize = FontSizeOverride > 0.0f ? FontSizeOverride : GetResolvedStyle().FontSize;
        const Ref<UIFont> resolvedFont = FontAsset ? FontAsset : (!GetFontName().empty() ? UIFont::GetFont(GetFontName()) : Ref<UIFont>{});
        if (WordWrap && WidthMode == UISizeMode::Fill)
            return { 0.0f, MeasureText(Text.empty() ? " " : Text, resolvedFont, fontSize).y + Padding.Vertical() };
        const UIVec2 sz = MeasureText(Text, resolvedFont, fontSize);
        return { sz.x + Padding.Horizontal(), sz.y + Padding.Vertical() };
    }

    void UILabel::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
        if (Text.empty())
            return;

        const UIStyleBox& style = GetResolvedStyle();
        const float fontSize = FontSizeOverride > 0.0f ? FontSizeOverride : style.FontSize;
        const UIColor color = UseColorOverride ? ColorOverride : style.TextColor;
        const Ref<UIFont> resolvedFont = FontAsset ? FontAsset : (!GetFontName().empty() ? UIFont::GetFont(GetFontName()) : Ref<UIFont>{});

        const UIRect b = GetBounds().Inset(Padding);
        std::string_view painted = (WordWrap && b.Width() > 1.0f) ? std::string_view(GetWrapped(b.Width(), fontSize).Text) : std::string_view(Text);

        // A line wider than the label is shortened: text never leaves the space its parent gave it.
        m_Elided = false;
        if (!WordWrap && Elide != UITextElide::None && b.Width() > 1.0f)
        {
            if (m_ElideSource != Text || m_ElideWidth != b.Width() || m_ElideFontSize != fontSize || m_ElideMode != Elide)
            {
                m_ElideSource = Text;
                m_ElideWidth = b.Width();
                m_ElideFontSize = fontSize;
                m_ElideMode = Elide;
                m_ElideResult = ElideText(Text, resolvedFont, fontSize, b.Width(), Elide);
            }
            m_Elided = m_ElideResult.size() != Text.size() || m_ElideResult != Text;
            painted = m_ElideResult;
        }

        UIVec2 pos = b.Min;
        if (HAlign == UIAlignment::Center || HAlign == UIAlignment::End ||
            VAlign == UIAlignment::Center || VAlign == UIAlignment::End)
        {
            const UIVec2 textSize = MeasureText(painted, resolvedFont, fontSize);
            if (HAlign == UIAlignment::Center)
                pos.x = b.Min.x + (b.Width() - textSize.x) * 0.5f;
            else if (HAlign == UIAlignment::End)
                pos.x = b.Max.x - textSize.x;

            if (VAlign == UIAlignment::Center)
                pos.y = b.Min.y + (b.Height() - textSize.y) * 0.5f;
            else if (VAlign == UIAlignment::End)
                pos.y = b.Max.y - textSize.y;
        }

        if (style.ShadowColor.a > 0.001f)
            drawList.AddText(painted, resolvedFont, pos + style.ShadowOffset, fontSize, style.ShadowColor);
        drawList.AddText(painted, resolvedFont, pos, fontSize, color, TextGlowColor, TextGlowBlur);
    }

    void UILabel::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(Text, FontSizeOverride, UseColorOverride, WordWrap, Elide, ColorOverride, FontAsset);
    }
}

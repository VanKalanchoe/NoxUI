#include "NoxUI/Core/UIUtf8.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIGlyphCache.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Core/UILog.h"
#include "NoxUI/Rendering/UIFont.h"
#include "Rendering/UIMSDFData.h"

namespace NoxUI
{
    UIDrawList::UIDrawList()
    {
        Clear(glm::vec2(1.0f, 1.0f));
    }

    void UIDrawList::Clear(const glm::vec2& viewportSize)
    {
        Touch();
        m_ViewportSize = glm::max(viewportSize, glm::vec2(1.0f));
        m_Primitives.clear();
        m_ClipRects.clear();
        m_ClipStack.clear();

        UIClipRect rootClip{};
        rootClip.rect = glm::vec4(0.0f, 0.0f, m_ViewportSize.x, m_ViewportSize.y);
        rootClip.cornerRadii = glm::vec4(0.0f);
        m_ClipRects.push_back(rootClip);
        m_ClipStack.push_back(0u);
        m_BlendStack.clear();
        m_BlendStack.push_back(UIBlendMode::Normal);
    }

    void UIDrawList::PushClipRect(const glm::vec2& min, const glm::vec2& max, const glm::vec4& cornerRadii)
    {
        Touch();
        const UIClipRect& parent = m_ClipRects[CurrentClipIndex()];
        glm::vec2 clampedMin = glm::max(min, glm::vec2(parent.rect.x, parent.rect.y));
        glm::vec2 clampedMax = glm::min(max, glm::vec2(parent.rect.z, parent.rect.w));
        clampedMax = glm::max(clampedMax, clampedMin);

        UIClipRect clip{};
        clip.rect = glm::vec4(clampedMin.x, clampedMin.y, clampedMax.x, clampedMax.y);
        clip.cornerRadii = cornerRadii;

        const uint32_t index = static_cast<uint32_t>(m_ClipRects.size());
        m_ClipRects.push_back(clip);
        m_ClipStack.push_back(index);
    }

    void UIDrawList::PushUnclampedClipRect(const glm::vec2& min, const glm::vec2& max, const glm::vec4& cornerRadii)
    {
        Touch();
        UIClipRect clip{};
        clip.rect = glm::vec4(min.x, min.y, std::max(min.x, max.x), std::max(min.y, max.y));
        clip.cornerRadii = cornerRadii;
        const uint32_t index = static_cast<uint32_t>(m_ClipRects.size());
        m_ClipRects.push_back(clip);
        m_ClipStack.push_back(index);
    }

    void UIDrawList::PopClipRect()
    {
        Touch();
        if (m_ClipStack.size() <= 1)
        {
            LogMessage(LogLevel::Warn, "UIDrawList::PopClipRect called with empty user clip stack");
            return;
        }
        m_ClipStack.pop_back();
    }

    void UIDrawList::AddRoundedRect(const glm::vec2& min, const glm::vec2& max, const glm::vec4& color,
                                    const glm::vec4& cornerRadii, float borderThickness, const glm::vec4& borderColor,
                                    const glm::vec4& shadowColor, const glm::vec2& shadowOffset, float shadowBlur)
    {
        Touch();
        if (max.x <= min.x || max.y <= min.y)
            return;

        UIPrimitive prim{};
        prim.bounds = glm::vec4(min.x, min.y, max.x, max.y);
        prim.color0 = color;
        prim.color1 = color;
        prim.borderColor = borderColor;
        prim.shadowColor = shadowColor;
        prim.cornerRadii = cornerRadii;
        prim.shadowOffset = shadowOffset;
        prim.shadowBlur = std::max(0.0f, shadowBlur);
        prim.borderThickness = std::max(0.0f, borderThickness);
        prim.type = UI_PRIM_ROUNDED_RECT;
        prim.clipIndex = CurrentClipIndex();
        prim.flags = UIPrimitiveFlags::PackBlend(CurrentBlendMode());
        m_Primitives.push_back(prim);
    }

    void UIDrawList::AddRoundedRectGradient(const glm::vec2& min, const glm::vec2& max,
                                            const glm::vec4& topColor, const glm::vec4& bottomColor,
                                            const glm::vec4& cornerRadii, float borderThickness, const glm::vec4& borderColor,
                                            const glm::vec4& shadowColor, const glm::vec2& shadowOffset, float shadowBlur,
                                            float gradientAngleDeg, bool radial)
    {
        Touch();
        if (max.x <= min.x || max.y <= min.y)
            return;

        constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
        UIPrimitive prim{};
        prim.bounds = glm::vec4(min.x, min.y, max.x, max.y);
        prim.color0 = topColor;
        prim.color1 = bottomColor;
        prim.borderColor = borderColor;
        prim.shadowColor = shadowColor;
        prim.cornerRadii = cornerRadii;
        prim.extraOrP2P3 = glm::vec4(gradientAngleDeg * kDegToRad, 0.0f, 0.0f, 0.0f);
        prim.shadowOffset = shadowOffset;
        prim.shadowBlur = std::max(0.0f, shadowBlur);
        prim.borderThickness = std::max(0.0f, borderThickness);
        prim.type = UI_PRIM_ROUNDED_RECT;
        prim.clipIndex = CurrentClipIndex();
        prim.flags = (radial ? UIPrimitiveFlags::RadialGradient : UIPrimitiveFlags::LinearGradient) |
                     UIPrimitiveFlags::PackBlend(CurrentBlendMode());
        m_Primitives.push_back(prim);
    }

    void UIDrawList::AddTexturedQuad(const glm::vec2& min, const glm::vec2& max, UITextureID textureId,
                                     const glm::vec2& uvMin, const glm::vec2& uvMax,
                                     const glm::vec4& tint, const glm::vec4& cornerRadii,
                                     float blurRadius, bool nearest)
    {
        Touch();
        if (max.x <= min.x || max.y <= min.y || textureId == kInvalidTextureID)
            return;

        UIPrimitive prim{};
        prim.bounds = glm::vec4(min.x, min.y, max.x, max.y);
        prim.color0 = tint;
        prim.cornerRadii = cornerRadii;
        prim.uvOrP0P1 = glm::vec4(uvMin.x, uvMin.y, uvMax.x, uvMax.y);
        prim.extraOrP2P3 = glm::vec4(std::max(0.0f, blurRadius), 0.0f, 0.0f, 0.0f);
        prim.type = UI_PRIM_TEXTURED_QUAD;
        prim.clipIndex = CurrentClipIndex();
        prim.textureIndex = static_cast<uint32_t>(textureId);
        prim.flags = (blurRadius > 0.01f ? UIPrimitiveFlags::BlurEffect : 0u) |
                     (nearest ? UIPrimitiveFlags::Nearest : 0u) |
                     UIPrimitiveFlags::PackBlend(CurrentBlendMode());
        m_Primitives.push_back(prim);
    }

    uint32_t UIDrawList::BuildImagePatches(const glm::vec2& min, const glm::vec2& max, const glm::vec2& textureSize, const glm::vec4& region,
                                           const UIThickness& slice, ImagePatch (&out)[9])
    {
        const glm::vec2 size = max - min;
        if (size.x <= 0.0f || size.y <= 0.0f)
            return 0;
        // Without the texture's size only the whole picture can be drawn.
        const bool sized = textureSize.x > 0.0f && textureSize.y > 0.0f;
        glm::vec2 from{ 0.0f }, extent = sized ? textureSize : glm::vec2(1.0f);
        if (sized && region.z > 0.0f && region.w > 0.0f)
        {
            from = { region.x, region.y };
            extent = { region.z, region.w };
        }
        const glm::vec2 texel = sized ? 1.0f / textureSize : glm::vec2(1.0f);
        const bool sliced = sized && (slice.Horizontal() > 0.0f || slice.Vertical() > 0.0f);
        if (!sliced)
        {
            out[0] = { glm::vec4(min, max), glm::vec4(from * texel, (from + extent) * texel) };
            return 1;
        }

        const float shrinkX = slice.Horizontal() > size.x ? size.x / slice.Horizontal() : 1.0f;
        const float shrinkY = slice.Vertical() > size.y ? size.y / slice.Vertical() : 1.0f;
        const float x[4] = { min.x, min.x + slice.Left * shrinkX, max.x - slice.Right * shrinkX, max.x };
        const float y[4] = { min.y, min.y + slice.Top * shrinkY, max.y - slice.Bottom * shrinkY, max.y };
        const float u[4] = { from.x, from.x + slice.Left, from.x + extent.x - slice.Right, from.x + extent.x };
        const float v[4] = { from.y, from.y + slice.Top, from.y + extent.y - slice.Bottom, from.y + extent.y };
        uint32_t count = 0;
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column)
            {
                if (x[column + 1] - x[column] <= 0.001f || y[row + 1] - y[row] <= 0.001f)
                    continue;
                out[count++] = { { x[column], y[row], x[column + 1], y[row + 1] },
                                 { u[column] * texel.x, v[row] * texel.y, u[column + 1] * texel.x, v[row + 1] * texel.y } };
            }
        return count;
    }

    void UIDrawList::AddImage(const glm::vec2& from, const glm::vec2& to, UITextureID textureId, const glm::vec2& textureSize,
                              const glm::vec4& region, const UIThickness& slice, bool nearest, const glm::vec4& tint,
                              const glm::vec4& cornerRadii, float blurRadius)
    {
        const glm::vec2 min = nearest ? SnapToPixel(from) : from, max = nearest ? SnapToPixel(to) : to;
        ImagePatch patches[9];
        const uint32_t count = BuildImagePatches(min, max, textureSize, region, slice, patches);
        for (uint32_t i = 0; i < count; ++i)
        {
            const ImagePatch& patch = patches[i];
            AddTexturedQuad({ patch.Bounds.x, patch.Bounds.y }, { patch.Bounds.z, patch.Bounds.w }, textureId, { patch.UV.x, patch.UV.y },
                            { patch.UV.z, patch.UV.w }, tint, count == 1 ? cornerRadii : glm::vec4(0.0f), blurRadius, nearest);
        }
    }

    bool UIDrawList::DrawCachedGlyph(UIGlyphCache& cache, const UIFont& font, float fontSizePx, uint32_t codepoint, double penX, double baselineY,
                                     const glm::vec4& color)
    {
        // The pen on a whole pixel plus a quarter-pixel phase the glyph was rasterized with; the baseline on a whole pixel.
        double whole = std::floor(penX);
        int phase = static_cast<int>(std::lround((penX - whole) * UIGlyphCache::kSubpixelPhases));
        if (phase >= UIGlyphCache::kSubpixelPhases)
        {
            whole += 1.0;
            phase = 0;
        }
        const UIGlyphCache::Glyph* glyph = cache.Find(font, fontSizePx, codepoint, phase);
        if (!glyph)
            return false;
        if (glyph->W == 0 || glyph->H == 0)
            return true; // (nothing to draw)
        const float x0 = static_cast<float>(whole) + static_cast<float>(glyph->X0);
        const float y0 = static_cast<float>(std::round(baselineY)) + static_cast<float>(glyph->Y0);
        UIPrimitive prim{};
        prim.bounds = glm::vec4(x0, y0, x0 + static_cast<float>(glyph->W), y0 + static_cast<float>(glyph->H));
        prim.color0 = color;
        prim.uvOrP0P1 = glyph->UV;
        prim.type = UI_PRIM_GLYPH_BITMAP;
        prim.clipIndex = CurrentClipIndex();
        prim.textureIndex = static_cast<uint32_t>(cache.GetTextureID());
        prim.flags = UIPrimitiveFlags::PackBlend(CurrentBlendMode());
        m_Primitives.push_back(prim);
        return true;
    }

    void UIDrawList::AddText(std::string_view text, const Ref<UIFont>& fontIn, const glm::vec2& position,
                             float fontSizePx, const glm::vec4& color,
                             const glm::vec4& glowColor, float glowBlur)
    {
        Touch();
        if (text.empty() || fontSizePx <= 0.0f)
            return;
        const glm::vec2 topLeftPos = SnapToPixel(position);

        Ref<UIFont> font = fontIn ? fontIn : UIFont::GetDefault();
        if (!font || !font->IsValid() || !font->GetMSDFData())
            return;

        const UITextureID atlasTexId = font->GetAtlasTextureID();
        if (atlasTexId == kInvalidTextureID)
            return;

        const auto& fontGeometry = font->GetMSDFData()->FontGeometry;
        const auto& metrics = fontGeometry.getMetrics();
        const double scale = static_cast<double>(fontSizePx) / (metrics.ascenderY - metrics.descenderY);

        const float texelW = 1.0f / static_cast<float>(std::max(font->GetAtlasWidth(), 1u));
        const float texelH = 1.0f / static_cast<float>(std::max(font->GetAtlasHeight(), 1u));
        const uint32_t atlasSlot = static_cast<uint32_t>(atlasTexId);

        double x = static_cast<double>(topLeftPos.x);
        double baselineY = static_cast<double>(topLeftPos.y) + metrics.ascenderY * scale;
        const double lineHeight = metrics.lineHeight * scale;

        const bool hasGlow = (glowBlur > 0.01f && glowColor.a > 0.001f);
        // Up to UIGlyphCache::kMaxPixelSize: glyphs rasterized at this size from the glyph cache, on whole pixels (the layout -- advances,
        // kerning, line height -- stays the distance field's, so measuring and drawing agree). Larger text, glowing text, and a glyph
        // the cache cannot give this frame, from the distance field.
        UIGlyphCache& glyphCache = UIGlyphCache::Get();
        const bool useGlyphCache = (!hasGlow) && (m_ForceMSDFDepth == 0) && fontSizePx <= UIGlyphCache::kMaxPixelSize &&
                                   glyphCache.GetTextureID() != kInvalidTextureID;

        const UIMSDFData& msdf = *font->GetMSDFData();
        const double spaceAdvance = msdf.SpaceAdvance;

        for (size_t i = 0; i < text.size();)
        {
            const uint32_t cp = DecodeUtf8(text, i);
            if (cp == '\r')
                continue;
            if (cp == '\n')
            {
                x = static_cast<double>(topLeftPos.x);
                baselineY += lineHeight;
                continue;
            }
            if (cp == ' ')
            {
                double adv = spaceAdvance;
                if (i < text.size())
                {
                    size_t peek = i;
                    const uint32_t nextCp = DecodeUtf8(text, peek);
                    if (nextCp < 256u)
                        msdf.PairAdvance(adv, ' ', static_cast<char>(nextCp));
                }
                x += adv * scale;
                continue;
            }
            if (cp == '\t')
            {
                x += 4.0 * spaceAdvance * scale;
                continue;
            }

            const auto* glyph = msdf.GlyphCodepoint(cp); // ('?' for a codepoint the font lacks)
            if (!glyph)
                continue;

            auto advanceForNext = [&](double& adv)
            {
                if (i < text.size())
                {
                    size_t peek = i;
                    const uint32_t nextCp = DecodeUtf8(text, peek);
                    if (cp < 256u && nextCp < 256u)
                        msdf.PairAdvance(adv, static_cast<char>(cp), static_cast<char>(nextCp));
                }
            };

            if (useGlyphCache && m_FingerprintOnly)
            {
                // (fingerprinting: the glyph as what decides its look -- codepoint, pen, size, colour -- without the glyph cache, which
                // would rasterize it now and give later glyphs other places in the atlas than drawing would)
                UIPrimitive prim{};
                prim.bounds = glm::vec4(static_cast<float>(x), static_cast<float>(baselineY), fontSizePx, static_cast<float>(glyph->getCodepoint()));
                prim.color0 = color;
                prim.type = UI_PRIM_GLYPH_BITMAP;
                prim.clipIndex = CurrentClipIndex();
                prim.flags = UIPrimitiveFlags::PackBlend(CurrentBlendMode());
                m_Primitives.push_back(prim);
                double advance = glyph->getAdvance();
                advanceForNext(advance);
                x += advance * scale;
                continue;
            }
            if (useGlyphCache && DrawCachedGlyph(glyphCache, *font, fontSizePx, glyph->getCodepoint(), x, baselineY, color))
            {
                double advance = glyph->getAdvance();
                advanceForNext(advance);
                x += advance * scale;
                continue;
            }

            double al = 0.0, ab = 0.0, ar = 0.0, at = 0.0;
            glyph->getQuadAtlasBounds(al, ab, ar, at);

            double pl = 0.0, pb = 0.0, pr = 0.0, pt = 0.0;
            glyph->getQuadPlaneBounds(pl, pb, pr, pt);

            if (pr > pl && pt > pb)
            {
                const float x0 = static_cast<float>(x + pl * scale);
                const float x1 = static_cast<float>(x + pr * scale);
                const float y0 = static_cast<float>(baselineY - pt * scale);
                const float y1 = static_cast<float>(baselineY - pb * scale);

                UIPrimitive prim{};
                prim.bounds = glm::vec4(x0, y0, x1, y1);
                prim.color0 = color;
                prim.uvOrP0P1 = glm::vec4(static_cast<float>(al) * texelW, static_cast<float>(at) * texelH,
                                          static_cast<float>(ar) * texelW, static_cast<float>(ab) * texelH);
                prim.type = UI_PRIM_MSDF_GLYPH;
                prim.clipIndex = CurrentClipIndex();
                prim.textureIndex = atlasSlot;
                prim.flags = UIPrimitiveFlags::PackBlend(CurrentBlendMode());
                if (hasGlow)
                {
                    prim.shadowColor = glowColor;
                    prim.shadowBlur = glowBlur;
                    prim.flags |= UIPrimitiveFlags::TextGlow;
                }
                m_Primitives.push_back(prim);
            }

            double advance = glyph->getAdvance();
            advanceForNext(advance);
            x += advance * scale;
        }
    }

    void UIDrawList::AddBezier(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3,
                               float thickness, const glm::vec4& color)
    {
        Touch();
        if (thickness <= 0.0f || color.a <= 0.0f)
            return;

        const glm::vec2 minP = glm::min(glm::min(p0, p1), glm::min(p2, p3));
        const glm::vec2 maxP = glm::max(glm::max(p0, p1), glm::max(p2, p3));

        UIPrimitive prim{};
        prim.bounds = glm::vec4(minP.x, minP.y, maxP.x, maxP.y);
        prim.color0 = color;
        prim.uvOrP0P1 = glm::vec4(p0.x, p0.y, p1.x, p1.y);
        prim.extraOrP2P3 = glm::vec4(p2.x, p2.y, p3.x, p3.y);
        prim.borderThickness = thickness;
        prim.type = UI_PRIM_CUBIC_BEZIER;
        prim.clipIndex = CurrentClipIndex();
        prim.flags = UIPrimitiveFlags::PackBlend(CurrentBlendMode());
        m_Primitives.push_back(prim);
    }

    void UIDrawList::AddVignette(const glm::vec2& min, const glm::vec2& max, const glm::vec4& color,
                                 float strength, float size, const glm::vec4& cornerRadii)
    {
        Touch();
        if (max.x <= min.x || max.y <= min.y || strength <= 0.001f || color.a <= 0.001f)
            return;

        UIPrimitive prim{};
        prim.bounds = glm::vec4(min.x, min.y, max.x, max.y);
        prim.color0 = color;
        prim.cornerRadii = cornerRadii;
        prim.extraOrP2P3 = glm::vec4(std::max(0.0f, strength), std::clamp(size, 0.01f, 1.5f), 0.0f, 0.0f);
        prim.type = UI_PRIM_VIGNETTE;
        prim.clipIndex = CurrentClipIndex();
        prim.flags = UIPrimitiveFlags::PackBlend(CurrentBlendMode());
        m_Primitives.push_back(prim);
    }

    void UIDrawList::AddNoise(const glm::vec2& min, const glm::vec2& max, const glm::vec4& color,
                              float amount, bool monochromatic, float seed, const glm::vec4& cornerRadii)
    {
        Touch();
        if (max.x <= min.x || max.y <= min.y || amount <= 0.001f || color.a <= 0.001f)
            return;

        UIPrimitive prim{};
        prim.bounds = glm::vec4(min.x, min.y, max.x, max.y);
        prim.color0 = color;
        prim.cornerRadii = cornerRadii;
        prim.extraOrP2P3 = glm::vec4(std::clamp(amount, 0.0f, 2.0f), monochromatic ? 1.0f : 0.0f, seed, 0.0f);
        prim.type = UI_PRIM_NOISE;
        prim.clipIndex = CurrentClipIndex();
        prim.flags = UIPrimitiveFlags::PackBlend(CurrentBlendMode());
        m_Primitives.push_back(prim);
    }

    void UIDrawList::TransformRange(size_t firstPrim, size_t firstClip, const glm::vec2& pivotPos, const glm::vec2& translate,
                                    const glm::vec2& scale, float opacity, float rotationDeg, const glm::vec2& skewDeg)
    {
        constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
        const bool hasRotOrSkew = (std::abs(rotationDeg) > 1e-4f || std::abs(skewDeg.x) > 1e-4f || std::abs(skewDeg.y) > 1e-4f);
        const bool hasXform = (translate.x != 0.0f || translate.y != 0.0f || scale.x != 1.0f || scale.y != 1.0f || hasRotOrSkew);
        const bool hasOpacity = (opacity < 0.9999f);
        if (!hasXform && !hasOpacity)
            return;

        const float rotRad = rotationDeg * kDegToRad;
        const float cosR = std::cos(rotRad);
        const float sinR = std::sin(rotRad);
        const float skX = std::tan(std::clamp(skewDeg.x, -80.0f, 80.0f) * kDegToRad);
        const float skY = std::tan(std::clamp(skewDeg.y, -80.0f, 80.0f) * kDegToRad);

        auto xformPt = [&](glm::vec2 pt) -> glm::vec2
        {
            glm::vec2 d = (pt - pivotPos) * scale;
            if (hasRotOrSkew)
            {
                const glm::vec2 sk{ d.x + d.y * skX, d.y + d.x * skY };
                d = { sk.x * cosR - sk.y * sinR, sk.x * sinR + sk.y * cosR };
            }
            return pivotPos + d + translate;
        };
        const float avgScale = 0.5f * (std::abs(scale.x) + std::abs(scale.y));

        for (size_t i = firstPrim; i < m_Primitives.size(); ++i)
        {
            UIPrimitive& p = m_Primitives[i];
            if (hasXform)
            {
                if (!hasRotOrSkew)
                {
                    const glm::vec2 pMin = xformPt({ p.bounds.x, p.bounds.y });
                    const glm::vec2 pMax = xformPt({ p.bounds.z, p.bounds.w });
                    p.bounds = { std::min(pMin.x, pMax.x), std::min(pMin.y, pMax.y), std::max(pMin.x, pMax.x), std::max(pMin.y, pMax.y) };
                }
                else if (p.type != UI_PRIM_CUBIC_BEZIER)
                {
                    const glm::vec2 oldCenter = 0.5f * glm::vec2(p.bounds.x + p.bounds.z, p.bounds.y + p.bounds.w);
                    const glm::vec2 half = 0.5f * glm::vec2(p.bounds.z - p.bounds.x, p.bounds.w - p.bounds.y) * glm::abs(scale);
                    const glm::vec2 newCenter = xformPt(oldCenter);
                    p.bounds = { newCenter.x - half.x, newCenter.y - half.y, newCenter.x + half.x, newCenter.y + half.y };
                    if (p.type != UI_PRIM_VIGNETTE && p.type != UI_PRIM_NOISE)
                    {
                        p.extraOrP2P3.y += rotRad;
                        p.extraOrP2P3.z += skX;
                        p.extraOrP2P3.w += skY;
                    }
                }
                p.cornerRadii *= avgScale;
                p.borderThickness *= avgScale;
                p.shadowBlur *= avgScale;
                p.shadowOffset *= scale;
                if (p.type == UI_PRIM_CUBIC_BEZIER)
                {
                    const glm::vec2 b0 = xformPt({ p.uvOrP0P1.x, p.uvOrP0P1.y });
                    const glm::vec2 b1 = xformPt({ p.uvOrP0P1.z, p.uvOrP0P1.w });
                    const glm::vec2 b2 = xformPt({ p.extraOrP2P3.x, p.extraOrP2P3.y });
                    const glm::vec2 b3 = xformPt({ p.extraOrP2P3.z, p.extraOrP2P3.w });
                    p.uvOrP0P1 = { b0.x, b0.y, b1.x, b1.y };
                    p.extraOrP2P3 = { b2.x, b2.y, b3.x, b3.y };
                    if (hasRotOrSkew)
                    {
                        const glm::vec2 mn = glm::min(glm::min(b0, b1), glm::min(b2, b3));
                        const glm::vec2 mx = glm::max(glm::max(b0, b1), glm::max(b2, b3));
                        p.bounds = { mn.x, mn.y, mx.x, mx.y };
                    }
                }
            }
            if (hasOpacity)
            {
                const float a = std::clamp(opacity, 0.0f, 1.0f);
                p.color0.a *= a;
                p.color1.a *= a;
                p.borderColor.a *= a;
                p.shadowColor.a *= a;
            }
        }
        if (hasXform)
        {
            const uint32_t outerIdx = CurrentClipIndex();
            const glm::vec4 outerRect = (outerIdx < m_ClipRects.size())
                ? m_ClipRects[outerIdx].rect
                : glm::vec4(0.0f, 0.0f, m_ViewportSize.x, m_ViewportSize.y);
            for (size_t i = firstClip; i < m_ClipRects.size(); ++i)
            {
                UIClipRect& c = m_ClipRects[i];
                glm::vec2 mn, mx;
                if (!hasRotOrSkew)
                {
                    const glm::vec2 cMin = xformPt({ c.rect.x, c.rect.y });
                    const glm::vec2 cMax = xformPt({ c.rect.z, c.rect.w });
                    mn = glm::min(cMin, cMax);
                    mx = glm::max(cMin, cMax);
                }
                else
                {
                    const glm::vec2 k0 = xformPt({ c.rect.x, c.rect.y });
                    const glm::vec2 k1 = xformPt({ c.rect.z, c.rect.y });
                    const glm::vec2 k2 = xformPt({ c.rect.z, c.rect.w });
                    const glm::vec2 k3 = xformPt({ c.rect.x, c.rect.w });
                    mn = glm::min(glm::min(k0, k1), glm::min(k2, k3));
                    mx = glm::max(glm::max(k0, k1), glm::max(k2, k3));
                }
                const float x0 = std::max(outerRect.x, mn.x);
                const float y0 = std::max(outerRect.y, mn.y);
                const float x1 = std::min(outerRect.z, mx.x);
                const float y1 = std::min(outerRect.w, mx.y);
                c.rect = { x0, y0, std::max(x0, x1), std::max(y0, y1) };
                c.cornerRadii *= avgScale;
            }
        }
        Touch();
    }
}

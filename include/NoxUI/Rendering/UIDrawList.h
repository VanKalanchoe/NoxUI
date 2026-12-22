#pragma once

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "NoxUI/Core/UIRef.h"
#include "NoxUI/Core/UITypes.h"

namespace NoxUI
{
    class UIFont;
    class UIGlyphCache;

    enum UIPrimitiveType : uint32_t
    {
        UI_PRIM_ROUNDED_RECT  = 0u,
        UI_PRIM_TEXTURED_QUAD = 1u,
        UI_PRIM_MSDF_GLYPH    = 2u,
        UI_PRIM_CUBIC_BEZIER  = 3u,
        UI_PRIM_GLYPH_BITMAP  = 4u, // a glyph from UIGlyphCache: 8-bit coverage, drawn texel for pixel
        UI_PRIM_VIGNETTE      = 5u, // cinematic radial vignette effect (color0, extra.x=strength, extra.y=size)
        UI_PRIM_NOISE         = 6u  // procedural film-grain noise effect (color0, extra.x=amount, extra.y=mono, extra.z=seed)
    };

    namespace UIPrimitiveFlags
    {
        inline constexpr uint32_t LinearGradient = 1u << 0;
        inline constexpr uint32_t RadialGradient = 1u << 1;
        inline constexpr uint32_t BlendShift     = 2u;
        inline constexpr uint32_t BlendMask      = 3u << 2u;
        inline constexpr uint32_t TextGlow       = 1u << 4;
        inline constexpr uint32_t BlurEffect     = 1u << 5;
        inline constexpr uint32_t Nearest        = 1u << 6; // (textured quads: hard texels, pixel art)

        inline constexpr uint32_t PackBlend(UIBlendMode mode)
        {
            return (static_cast<uint32_t>(mode) & 3u) << BlendShift;
        }
        inline constexpr UIBlendMode UnpackBlend(uint32_t flags)
        {
            return static_cast<UIBlendMode>((flags & BlendMask) >> BlendShift);
        }
    }

    struct UIClipRect
    {
        glm::vec4 rect;        // (minX, minY, maxX, maxY) in pixels
        glm::vec4 cornerRadii; // (topLeft, topRight, bottomRight, bottomLeft)
    };

    struct UIPrimitive
    {
        glm::vec4 bounds;          // (minX, minY, maxX, maxY) in pixels
        glm::vec4 color0;          // primary fill / tint
        glm::vec4 color1;          // secondary gradient color / MSDF outline color
        glm::vec4 borderColor;     // border RGBA
        glm::vec4 shadowColor;     // drop shadow RGBA
        glm::vec4 cornerRadii;     // (topLeft, topRight, bottomRight, bottomLeft)
        glm::vec4 uvOrP0P1;        // Textured/MSDF: (uMin, vMin, uMax, vMax); Bezier: (p0.xy, p1.xy)
        glm::vec4 extraOrP2P3;     // Bezier: (p2.xy, p3.xy); RoundedRect: (gradientAngle, strokeWidth, 0, 0)
        glm::vec2 shadowOffset;    // drop shadow offset in pixels
        float shadowBlur;          // drop shadow blur radius in pixels (0 = disabled)
        float borderThickness;
        uint32_t type;             // UIPrimitiveType
        uint32_t clipIndex;        // index into UIClipRect buffer
        uint32_t textureIndex;     // backend texture descriptor slot / ID
        uint32_t flags;            // bit 0: gradient enabled, bit 1: MSDF outline enabled
    };

    // Collects resolution-independent 2D SDF UI primitives for one viewport frame.
    // Coordinates are in output pixels with origin at top-left (x right, y down).
    // What an element painted last for its fingerprint (UIElement::HashPaintOutput): compared with what it paints now, and a version
    // that changes when they differ -- comparing is exact, and cheaper than hashing every primitive every frame.
    struct UIPaintMemo
    {
        std::vector<UIPrimitive> Primitives;
        std::vector<UIClipRect> ClipRects;
        uint64_t Version = 0;
        // Painted once a frame per bounds: a frame fingerprints an element several times (the idle check, the layout and paint
        // keys), and what the callbacks give does not change within one.
        uint64_t Frame = 0;
        UIRect Bounds{};
    };

    class UIDrawList
    {
    public:
        UIDrawList();

        void Clear(const glm::vec2& viewportSize);

        void PushClipRect(const glm::vec2& min, const glm::vec2& max, const glm::vec4& cornerRadii = glm::vec4(0.0f));
        // Pushes a local-space clip without intersecting the parent clip (used before painting a RenderTransform subtree
        // so TransformRange can map local clips to screen space and intersect with the parent clip afterwards).
        void PushUnclampedClipRect(const glm::vec2& min, const glm::vec2& max, const glm::vec4& cornerRadii = glm::vec4(0.0f));
        void PopClipRect();

        void AddRoundedRect(const glm::vec2& min, const glm::vec2& max, const glm::vec4& color,
                            const glm::vec4& cornerRadii = glm::vec4(0.0f),
                            float borderThickness = 0.0f, const glm::vec4& borderColor = glm::vec4(0.0f),
                            const glm::vec4& shadowColor = glm::vec4(0.0f),
                            const glm::vec2& shadowOffset = glm::vec2(0.0f), float shadowBlur = 0.0f);

        void AddRoundedRectGradient(const glm::vec2& min, const glm::vec2& max,
                                    const glm::vec4& topColor, const glm::vec4& bottomColor,
                                    const glm::vec4& cornerRadii = glm::vec4(0.0f),
                                    float borderThickness = 0.0f, const glm::vec4& borderColor = glm::vec4(0.0f),
                                    const glm::vec4& shadowColor = glm::vec4(0.0f),
                                    const glm::vec2& shadowOffset = glm::vec2(0.0f), float shadowBlur = 0.0f,
                                    float gradientAngleDeg = 0.0f, bool radial = false);

        void AddTexturedQuad(const glm::vec2& min, const glm::vec2& max, UITextureID textureId,
                             const glm::vec2& uvMin = glm::vec2(0.0f, 0.0f),
                             const glm::vec2& uvMax = glm::vec2(1.0f, 1.0f),
                             const glm::vec4& tint = glm::vec4(1.0f),
                             const glm::vec4& cornerRadii = glm::vec4(0.0f),
                             float blurRadius = 0.0f, bool nearest = false);

        // A picture's part (`region`: x, y, width, height in texels from the top left; width 0 is the whole picture), optionally as a
        // nine-slice: corners of `slice` texels keep their size (one texel is one UI unit), the edges and the centre stretch. A box
        // smaller than its corners shrinks them. Every patch's UVs stay inside the region.
        struct ImagePatch
        {
            glm::vec4 Bounds{ 0.0f }; // min, max
            glm::vec4 UV{ 0.0f };     // min, max
        };
        static uint32_t BuildImagePatches(const glm::vec2& min, const glm::vec2& max, const glm::vec2& textureSize, const glm::vec4& region,
                                          const UIThickness& slice, ImagePatch (&out)[9]);
        void AddImage(const glm::vec2& min, const glm::vec2& max, UITextureID textureId, const glm::vec2& textureSize, const glm::vec4& region,
                      const UIThickness& slice, bool nearest, const glm::vec4& tint = glm::vec4(1.0f), const glm::vec4& cornerRadii = glm::vec4(0.0f),
                      float blurRadius = 0.0f);

        void AddText(std::string_view text, const Ref<UIFont>& font, const glm::vec2& topLeftPos,
                     float fontSizePx, const glm::vec4& color,
                     const glm::vec4& glowColor = glm::vec4(0.0f), float glowBlur = 0.0f);

        void AddBezier(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec2& p3,
                       float thickness, const glm::vec4& color);

        void AddVignette(const glm::vec2& min, const glm::vec2& max, const glm::vec4& color,
                         float strength = 64.0f, float size = 0.25f, const glm::vec4& cornerRadii = glm::vec4(0.0f));

        void AddNoise(const glm::vec2& min, const glm::vec2& max, const glm::vec4& color,
                      float amount = 1.0f, bool monochromatic = true, float seed = 0.0f,
                      const glm::vec4& cornerRadii = glm::vec4(0.0f));

        void PushBlendMode(UIBlendMode mode) { m_BlendStack.push_back(mode); }
        void PopBlendMode() { if (m_BlendStack.size() > 1) m_BlendStack.pop_back(); }
        UIBlendMode CurrentBlendMode() const { return m_BlendStack.empty() ? UIBlendMode::Normal : m_BlendStack.back(); }

        // Applies a 2D paint-time transform (scale, rotation, skew around pivot + translate) and opacity multiplier to a painted range.
        void TransformRange(size_t firstPrim, size_t firstClip, const glm::vec2& pivotPos, const glm::vec2& translate,
                            const glm::vec2& scale, float opacity, float rotationDeg = 0.0f, const glm::vec2& skewDeg = glm::vec2(0.0f));

        const std::vector<UIPrimitive>& GetPrimitives() const { return m_Primitives; }
        const std::vector<UIClipRect>& GetClipRects() const { return m_ClipRects; }
        const glm::vec2& GetViewportSize() const { return m_ViewportSize; }
        bool IsEmpty() const { return m_Primitives.empty(); }
        // Changes with every change to the list (a copy keeps it: the same revision, the same content). UIContext leaves a list it
        // drew untouched on an idle frame only when its revision is still the one it left; a backend can skip an upload the same way.
        uint64_t GetRevision() const { return m_Revision; }
        // A list painted only to fingerprint what would be drawn (UIElement::HashPaintOutput): text records its glyphs (codepoint,
        // pen, size, colour) without asking the glyph cache, which must not rasterize or place glyphs for a list nobody draws.
        void SetFingerprintOnly(bool enabled) { m_FingerprintOnly = enabled; }
        bool IsFingerprintOnly() const { return m_FingerprintOnly; }
        // Output pixels per layout unit while UIContext scales the whole UI (its UI scale; 1 otherwise). Raster images drawn at layout
        // sizes (SVG icons) are rasterized at size * this so they stay sharp after the list is scaled.
        void SetRasterScale(float scale) { m_RasterScale = scale > 0.0f ? scale : 1.0f; }
        float GetRasterScale() const { return m_RasterScale; }
        // Hard-texel pictures and the start of a text go to the nearest output pixel (UIContext::SetWholeNumberScale): a centred
        // element may lie on half a unit, which would cut a pixel-art picture between its texels and show seams in its nine-slice.
        void SetPixelSnap(bool enabled) { m_PixelSnap = enabled; }
        glm::vec2 SnapToPixel(const glm::vec2& position) const { return m_PixelSnap ? glm::floor(position * m_RasterScale + 0.5f) / m_RasterScale : position; }
        // Forces MSDF rendering for subtrees with non-identity scale (keeps zoomed text infinitely crisp).
        void PushForceMSDF() { ++m_ForceMSDFDepth; }
        void PopForceMSDF() { if (m_ForceMSDFDepth > 0) --m_ForceMSDFDepth; }

        // Incremental paint (UIContext::SetPaintCache): an element whose output is the same as last frame's is copied from the last
        // frame's list instead of painted again. Its primitives were clipped either by the clip it was painted under (`oldOuter`) or by
        // clips it pushed itself, which follow `oldClipFirst` in the old list: those clip rects are appended too, and every primitive
        // takes the matching index here (the current clip, or the copied rect).
        uint32_t GetCurrentClipIndex() const { return CurrentClipIndex(); }
        size_t GetClipStackDepth() const { return m_ClipStack.size(); }
        void AppendFrom(const UIDrawList& old, uint32_t oldPrimFirst, uint32_t primCount, uint32_t oldClipFirst, uint32_t clipCount, uint32_t oldOuter)
        {
            if (primCount == 0 && clipCount == 0)
                return;
            Touch();
            const uint32_t outer = CurrentClipIndex();
            const uint32_t clipFirst = static_cast<uint32_t>(m_ClipRects.size());
            m_ClipRects.insert(m_ClipRects.end(), old.m_ClipRects.begin() + oldClipFirst, old.m_ClipRects.begin() + oldClipFirst + clipCount);
            const size_t first = m_Primitives.size();
            m_Primitives.insert(m_Primitives.end(), old.m_Primitives.begin() + oldPrimFirst, old.m_Primitives.begin() + oldPrimFirst + primCount);
            if (outer == oldOuter && clipFirst == oldClipFirst) // (nothing moved: the indices hold as they are)
                return;
            for (size_t i = first; i < m_Primitives.size(); ++i)
            {
                uint32_t& index = m_Primitives[i].clipIndex;
                index = index == oldOuter ? outer : index - oldClipFirst + clipFirst;
            }
        }
        // The pixels a primitive can change when drawn: its quad (with the padding the vertex shader gives a shadow or a curve) within
        // its clip rect (whose edge fades over half a pixel), in whole pixels -- what a partial redraw must redraw where it was or is.
        // Empty (Min == Max) when it changes none.
        static UIRect PrimitiveExtent(const UIPrimitive& prim, const UIClipRect& clip)
        {
            glm::vec2 padMin(0.0f), padMax(0.0f);
            if (prim.type == UI_PRIM_ROUNDED_RECT && prim.shadowBlur > 0.0f)
            {
                const float expand = prim.shadowBlur * 1.5f;
                padMin = glm::max(glm::vec2(0.0f), glm::vec2(expand) - prim.shadowOffset);
                padMax = glm::max(glm::vec2(0.0f), glm::vec2(expand) + prim.shadowOffset);
            }
            else if (prim.type == UI_PRIM_CUBIC_BEZIER)
            {
                padMin = padMax = glm::vec2(prim.borderThickness * 0.5f + 2.0f);
            }
            else if (prim.type == UI_PRIM_MSDF_GLYPH && (prim.flags & UIPrimitiveFlags::TextGlow) != 0u && prim.shadowBlur > 0.0f)
            {
                padMin = padMax = glm::vec2(prim.shadowBlur * 0.5f + 2.0f);
            }
            glm::vec2 bMin = glm::vec2(prim.bounds.x, prim.bounds.y) - padMin;
            glm::vec2 bMax = glm::vec2(prim.bounds.z, prim.bounds.w) + padMax;
            // Expand AABB if primitive is rotated or skewed (extraOrP2P3.yzw on non-bezier primitives)
            if (prim.type != UI_PRIM_CUBIC_BEZIER && prim.type != UI_PRIM_VIGNETTE && prim.type != UI_PRIM_NOISE)
            {
                const float rot = prim.extraOrP2P3.y;
                const float sx = prim.extraOrP2P3.z;
                const float sy = prim.extraOrP2P3.w;
                if (rot != 0.0f || sx != 0.0f || sy != 0.0f)
                {
                    const glm::vec2 c = 0.5f * (bMin + bMax);
                    const glm::vec2 h = 0.5f * (bMax - bMin);
                    const float cs = std::cos(rot), sn = std::sin(rot);
                    const glm::vec2 offs[4] = { {-h.x,-h.y}, {h.x,-h.y}, {h.x,h.y}, {-h.x,h.y} };
                    glm::vec2 rMin(1e30f), rMax(-1e30f);
                    for (const glm::vec2& o : offs)
                    {
                        const glm::vec2 sk{ o.x + sx * o.y, o.y + sy * o.x };
                        const glm::vec2 rp{ c.x + sk.x * cs - sk.y * sn, c.y + sk.x * sn + sk.y * cs };
                        rMin = glm::min(rMin, rp);
                        rMax = glm::max(rMax, rp);
                    }
                    bMin = rMin - 1.0f;
                    bMax = rMax + 1.0f;
                }
            }
            glm::vec2 lo = glm::max(bMin, glm::vec2(clip.rect.x, clip.rect.y) - 0.5f);
            glm::vec2 hi = glm::min(bMax, glm::vec2(clip.rect.z, clip.rect.w) + 0.5f);
            if (!(hi.x > lo.x && hi.y > lo.y)) // (NaN too)
                return {};
            return { glm::floor(lo), glm::ceil(hi) };
        }

        // Exchanges the contents (primitives, clip rects) with `other`: UIContext keeps the last frame's list for AppendFrom without
        // copying it.
        void SwapContents(UIDrawList& other)
        {
            m_Primitives.swap(other.m_Primitives);
            m_ClipRects.swap(other.m_ClipRects);
            m_ClipStack.swap(other.m_ClipStack);
            m_BlendStack.swap(other.m_BlendStack);
            std::swap(m_ViewportSize, other.m_ViewportSize);
            Touch();
            other.Touch();
        }

    private:
        void Touch() { m_Revision = s_RevisionCounter.fetch_add(1, std::memory_order_relaxed) + 1; }
        uint32_t CurrentClipIndex() const { return m_ClipStack.empty() ? 0u : m_ClipStack.back(); }
        // One glyph from the glyph cache at the pen (snapped to the pixel grid); false: draw it from the distance field.
        bool DrawCachedGlyph(UIGlyphCache& cache, const UIFont& font, float fontSizePx, uint32_t codepoint, double penX, double baselineY,
                             const glm::vec4& color);

        std::vector<UIPrimitive> m_Primitives;
        std::vector<UIClipRect> m_ClipRects;
        std::vector<uint32_t> m_ClipStack;
        std::vector<UIBlendMode> m_BlendStack;
        glm::vec2 m_ViewportSize{ 1.0f, 1.0f };
        uint64_t m_Revision = 0;
        bool m_FingerprintOnly = false;
        int m_ForceMSDFDepth = 0;
        float m_RasterScale = 1.0f;
        bool m_PixelSnap = false;
        inline static std::atomic<uint64_t> s_RevisionCounter{ 0 };
    };
}

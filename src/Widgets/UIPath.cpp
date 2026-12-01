#include "NoxUI/Widgets/UIPath.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UISvg.h"
#include "NoxUI/Widgets/UIImage.h"

namespace NoxUI
{
    UIPath::UIPath(std::string data, float size)
        : Size(size)
    {
        StyleClass = "Label";
        DrawBackground = false;
        HitTestMode = UIHitTestMode::PassThrough;
        SetData(data);
    }

    void UIPath::SetData(const std::string& data)
    {
        if (m_Data == data && !m_Segments.empty())
            return;
        m_Data = data;
        ParsePath();
    }

    void UIPath::ParsePath()
    {
        m_Segments.clear();
        const char* p = m_Data.c_str();
        const char* end = p + m_Data.size();

        auto skipSep = [&]()
        {
            while (p < end && (std::isspace(static_cast<unsigned char>(*p)) || *p == ','))
                ++p;
        };
        auto readNum = [&](float& out) -> bool
        {
            skipSep();
            if (p >= end) return false;
            char* next = nullptr;
            out = std::strtof(p, &next);
            if (next == p) return false;
            p = next;
            return true;
        };
        auto addLine = [&](UIVec2 a, UIVec2 b)
        {
            m_Segments.push_back({ a, a + (b - a) * 0.3333f, a + (b - a) * 0.6667f, b });
        };

        UIVec2 cur{ 0.0f, 0.0f };
        UIVec2 subStart{ 0.0f, 0.0f };
        char cmd = 0;

        while (p < end)
        {
            skipSep();
            if (p >= end) break;
            if (std::isalpha(static_cast<unsigned char>(*p)))
            {
                cmd = *p++;
            }
            else if (cmd == 0)
            {
                ++p;
                continue;
            }

            const bool rel = std::islower(static_cast<unsigned char>(cmd)) != 0;
            const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(cmd)));

            if (upper == 'M')
            {
                float x = 0, y = 0;
                if (!readNum(x) || !readNum(y)) break;
                cur = rel ? (cur + UIVec2(x, y)) : UIVec2(x, y);
                subStart = cur;
                cmd = rel ? 'l' : 'L';
            }
            else if (upper == 'L')
            {
                float x = 0, y = 0;
                if (!readNum(x) || !readNum(y)) break;
                const UIVec2 next = rel ? (cur + UIVec2(x, y)) : UIVec2(x, y);
                addLine(cur, next);
                cur = next;
            }
            else if (upper == 'H')
            {
                float x = 0;
                if (!readNum(x)) break;
                const UIVec2 next{ rel ? cur.x + x : x, cur.y };
                addLine(cur, next);
                cur = next;
            }
            else if (upper == 'V')
            {
                float y = 0;
                if (!readNum(y)) break;
                const UIVec2 next{ cur.x, rel ? cur.y + y : y };
                addLine(cur, next);
                cur = next;
            }
            else if (upper == 'C')
            {
                float x1 = 0, y1 = 0, x2 = 0, y2 = 0, x = 0, y = 0;
                if (!readNum(x1) || !readNum(y1) || !readNum(x2) || !readNum(y2) || !readNum(x) || !readNum(y)) break;
                const UIVec2 base = rel ? cur : UIVec2(0.0f);
                const UIVec2 c1 = base + UIVec2(x1, y1);
                const UIVec2 c2 = base + UIVec2(x2, y2);
                const UIVec2 dest = base + UIVec2(x, y);
                m_Segments.push_back({ cur, c1, c2, dest });
                cur = dest;
            }
            else if (upper == 'Q')
            {
                float x1 = 0, y1 = 0, x = 0, y = 0;
                if (!readNum(x1) || !readNum(y1) || !readNum(x) || !readNum(y)) break;
                const UIVec2 base = rel ? cur : UIVec2(0.0f);
                const UIVec2 q = base + UIVec2(x1, y1);
                const UIVec2 dest = base + UIVec2(x, y);
                const UIVec2 c1 = cur + (q - cur) * (2.0f / 3.0f);
                const UIVec2 c2 = dest + (q - dest) * (2.0f / 3.0f);
                m_Segments.push_back({ cur, c1, c2, dest });
                cur = dest;
            }
            else if (upper == 'Z')
            {
                if (glm::length(cur - subStart) > 1e-4f)
                    addLine(cur, subStart);
                cur = subStart;
                cmd = 0;
            }
            else
            {
                cmd = 0;
            }
        }
    }

    UIVec2 UIPath::ComputeDesiredSize()
    {
        const float s = std::max(8.0f, Size);
        return { s + Padding.Horizontal(), s + Padding.Vertical() };
    }

    void UIPath::OnPaint(UIDrawList& dl, const UITheme& theme)
    {
        UIElement::OnPaint(dl, theme);
        if (m_Segments.empty())
            return;

        const UIRect inner = GetBounds().Inset(Padding);
        if (inner.Width() <= 1.0f || inner.Height() <= 1.0f)
            return;

        const float vbW = std::max(1e-3f, ViewBox.z);
        const float vbH = std::max(1e-3f, ViewBox.w);
        const float scale = std::min(inner.Width() / vbW, inner.Height() / vbH);
        const UIVec2 drawSz{ vbW * scale, vbH * scale };
        const UIVec2 origin = inner.Min + (inner.Size() - drawSz) * 0.5f;

        auto mapPt = [&](const UIVec2& pt) -> UIVec2
        {
            return origin + UIVec2(pt.x - ViewBox.x, pt.y - ViewBox.y) * scale;
        };

        const UIStyleBox& style = GetResolvedStyle();

        if (UseFill && !m_Data.empty())
        {
            UIStateHasher kh;
            kh(m_Data, ViewBox, EvenOdd);
            const uint64_t key = kh.Value() | 1ull;
            if (m_FillCacheKey != key || m_FillTexture == kInvalidTextureID)
            {
                m_FillCacheKey = key;
                const uint32_t maxDim = 256u;
                const float aspect = vbW / vbH;
                const uint32_t rw = aspect >= 1.0f ? maxDim : std::max(16u, static_cast<uint32_t>(std::lround(maxDim * aspect)));
                const uint32_t rh = aspect >= 1.0f ? std::max(16u, static_cast<uint32_t>(std::lround(maxDim / aspect))) : maxDim;
                UISvgImage img;
                if (UISvg::RasterizePathData(m_Data, ViewBox, { 1.0f, 1.0f, 1.0f, 1.0f }, { 0, 0, 0, 0 }, 0.0f, rw, rh, img, EvenOdd))
                    m_FillTexture = UIImage::UploadTextureRGBA8(img.Width, img.Height, img.PixelsRGBA8.data(), true);
            }
            if (m_FillTexture != kInvalidTextureID)
                dl.AddTexturedQuad(origin, origin + drawSz, m_FillTexture, { 0.0f, 0.0f }, { 1.0f, 1.0f }, FillColor, { 0, 0, 0, 0 }, BlurRadius);
        }

        if (StrokeWidth > 0.0f && (!UseFill || UseCustomStroke))
        {
            const UIColor col = UseCustomStroke ? StrokeColor : style.TextColor;
            const float sw = std::max(1.0f, StrokeWidth * scale);
            for (const CubicSeg& seg : m_Segments)
                dl.AddBezier(mapPt(seg.P0), mapPt(seg.P1), mapPt(seg.P2), mapPt(seg.P3), sw, col);
        }
    }

    void UIPath::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(m_Data, ViewBox, UseCustomStroke, StrokeColor, StrokeWidth, UseFill, FillColor, EvenOdd, Size);
    }
}

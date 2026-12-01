#include "NoxUI/Widgets/UIVideo.h"

#include <algorithm>
#include <cmath>

#include "NoxUI/Rendering/UIDrawList.h"

namespace NoxUI
{
    UIVideo::UIVideo(std::string src)
    {
        StyleClass = "Surface";
        DrawBackground = false;
        HitTestMode = UIHitTestMode::PassThrough;
        if (!src.empty())
            SetSource(src);
    }

    UIVideo::~UIVideo()
    {
        ReleaseVideoResources();
    }

    void UIVideo::SetDecoderFactory(DecoderFactory factory)
    {
        s_DecoderFactory = std::move(factory);
    }

    void UIVideo::ReleaseVideoResources()
    {
        m_Decoder.reset();
        if (m_FrameTexId != kInvalidTextureID)
        {
            UIImage::DestroyTexture(m_FrameTexId);
            m_FrameTexId = kInvalidTextureID;
        }
        m_FrameTexW = 0;
        m_FrameTexH = 0;
        m_FrameSize = { 0.0f, 0.0f };
        m_DecodedFrames = 0;
        m_OpenAttempted = false;
    }

    void UIVideo::EnsureOpened()
    {
        if (m_OpenAttempted || m_Source.empty() || !s_DecoderFactory)
            return;
        m_OpenAttempted = true;

        std::filesystem::path resolved(m_Source);
        std::error_code ec;
        if (!std::filesystem::exists(resolved, ec) && s_PathResolver)
            resolved = s_PathResolver(resolved);
        if (!std::filesystem::exists(resolved, ec))
        {
            std::filesystem::path dir = std::filesystem::current_path(ec);
            for (int depth = 0; depth < 5 && !dir.empty(); ++depth)
            {
                auto cand = dir / resolved;
                if (std::filesystem::exists(cand, ec)) { resolved = cand; break; }
                auto parent = dir.parent_path();
                if (parent == dir) break;
                dir = parent;
            }
        }

        auto dec = s_DecoderFactory();
        if (dec && dec->Open(resolved.string(), Loop))
            m_Decoder = std::move(dec);
    }

    void UIVideo::SetSource(const std::string& path)
    {
        if (m_Source == path && (m_Decoder || path.empty()))
            return;
        m_Source = path;
        ReleaseVideoResources();
        if (!path.empty())
            EnsureOpened();
    }

    void UIVideo::SetPoster(const std::string& path)
    {
        m_Poster = path;
        m_PosterTexId = kInvalidTextureID;
        m_PosterSize = { 0.0f, 0.0f };
        if (!path.empty())
        {
            uint32_t w = 0, h = 0;
            if (UIImage::LoadTexturePath(path, m_PosterTexId, w, h))
                m_PosterSize = { static_cast<float>(w), static_cast<float>(h) };
        }
    }

    void UIVideo::OnUpdate(float dt)
    {
        UIElement::OnUpdate(dt);
        if (!m_OpenAttempted && !m_Source.empty() && s_DecoderFactory)
            EnsureOpened();

        if (!Playing)
            return;
        m_Phase += dt;
        if (m_Phase > 628.31853f)
            m_Phase -= 628.31853f;

        if (m_Decoder)
        {
            uint32_t w = 0, h = 0;
            if (m_Decoder->Advance(dt, m_FramePixels, w, h) && !m_FramePixels.empty() && w > 0 && h > 0)
            {
                if (m_FrameTexId != kInvalidTextureID && m_FrameTexW == w && m_FrameTexH == h)
                {
                    UIImage::UpdateTextureRGBA8(m_FrameTexId, w, h, m_FramePixels.data());
                }
                else
                {
                    if (m_FrameTexId != kInvalidTextureID)
                        UIImage::DestroyTexture(m_FrameTexId);
                    m_FrameTexId = UIImage::UploadTextureRGBA8(w, h, m_FramePixels.data(), true);
                    m_FrameTexW = w;
                    m_FrameTexH = h;
                }
                m_FrameSize = { static_cast<float>(w), static_cast<float>(h) };
                ++m_DecodedFrames;
            }
        }
    }

    UIVec2 UIVideo::ComputeDesiredSize()
    {
        if (m_FrameSize.x > 0.0f && m_FrameSize.y > 0.0f)
            return m_FrameSize;
        if (m_PosterSize.x > 0.0f && m_PosterSize.y > 0.0f)
            return m_PosterSize;
        return { 320.0f, 180.0f };
    }

    void UIVideo::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
        const UIRect& b = GetBounds();
        if (b.Width() <= 1.0f || b.Height() <= 1.0f)
            return;

        if (!m_OpenAttempted && !m_Source.empty() && s_DecoderFactory)
            EnsureOpened();

        if (m_PosterTexId == kInvalidTextureID && !m_Poster.empty())
        {
            uint32_t w = 0, h = 0;
            if (UIImage::LoadTexturePath(m_Poster, m_PosterTexId, w, h))
                m_PosterSize = { static_cast<float>(w), static_cast<float>(h) };
        }

        const UITextureID activeTex = (m_FrameTexId != kInvalidTextureID) ? m_FrameTexId : m_PosterTexId;
        const UIVec2 texSz = (m_FrameTexId != kInvalidTextureID) ? m_FrameSize : m_PosterSize;
        const UICornerRadius cr = InlineStyle.CornerRadius.value_or(UICornerRadius::All(0.0f));
        const glm::vec4 rad = cr.ToVec4();

        if (activeTex != kInvalidTextureID)
        {
            glm::vec2 drawMin = b.Min;
            glm::vec2 drawMax = b.Max;
            glm::vec2 uvMin{ 0.0f, 0.0f };
            glm::vec2 uvMax{ 1.0f, 1.0f };
            if (texSz.x > 0.0f && texSz.y > 0.0f)
            {
                const float boxW = b.Width();
                const float boxH = b.Height();
                if (Stretch == UIImageStretch::Uniform)
                {
                    const float s = std::min(boxW / texSz.x, boxH / texSz.y);
                    const float w = texSz.x * s;
                    const float h = texSz.y * s;
                    drawMin = b.Min + glm::vec2((boxW - w) * 0.5f, (boxH - h) * 0.5f);
                    drawMax = drawMin + glm::vec2(w, h);
                }
                else if (Stretch == UIImageStretch::UniformToFill)
                {
                    const float s = std::max(boxW / texSz.x, boxH / texSz.y);
                    const float visW = boxW / (texSz.x * s);
                    const float visH = boxH / (texSz.y * s);
                    uvMin = { (1.0f - visW) * 0.5f, (1.0f - visH) * 0.5f };
                    uvMax = { 1.0f - uvMin.x, 1.0f - uvMin.y };
                }
            }
            drawList.AddTexturedQuad(drawMin, drawMax, activeTex, uvMin, uvMax, Tint, rad, BlurRadius);
            return;
        }

        // Smooth layered drifting radial mist plumes as a zero-dependency ambient smoke fallback for undecoded video layers.
        if (AmbientSmokeFallback)
        {
            const float w = b.Width();
            const float h = b.Height();
            const float t = m_Phase;
            for (int i = 0; i < 5; ++i)
            {
                const float fi = static_cast<float>(i);
                const float cx = b.Min.x + w * (0.12f + 0.19f * fi + 0.06f * std::sin(t * (0.28f + fi * 0.07f) + fi * 1.7f));
                const float cy = b.Min.y + h * (0.52f + 0.14f * std::cos(t * (0.22f + fi * 0.05f) + fi * 2.1f));
                const float rx = w * (0.24f + 0.05f * std::sin(fi * 1.3f));
                const float ry = h * (0.36f + 0.07f * std::cos(fi * 1.1f));
                const float pulse = 0.72f + 0.28f * std::sin(t * 0.45f + fi * 1.4f);
                const UIColor inner{ Tint.r, Tint.g, Tint.b, Tint.a * 0.22f * pulse };
                const UIColor outer{ Tint.r, Tint.g, Tint.b, 0.0f };
                drawList.AddRoundedRectGradient(
                    { cx - rx, cy - ry }, { cx + rx, cy + ry },
                    inner, outer,
                    glm::vec4(std::min(rx, ry)),
                    0.0f, { 0, 0, 0, 0 },
                    { 0, 0, 0, 0 }, { 0, 0 }, 0.0f,
                    0.0f, true
                );
            }
        }
    }

    void UIVideo::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        // Quantize phase at 30Hz when animating procedural fallback so idle-frame checks remain predictable when paused.
        const int phaseTick = (Playing && AmbientSmokeFallback && m_FrameTexId == kInvalidTextureID && m_PosterTexId == kInvalidTextureID)
            ? static_cast<int>(m_Phase * 30.0f)
            : 0;
        h(m_Source, m_Poster, Loop, Playing, AmbientSmokeFallback, Tint, static_cast<uint8_t>(Stretch),
          m_FrameTexId, m_PosterTexId, m_DecodedFrames, phaseTick);
    }
}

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

    void UIVideo::SetDecoderFactory(DecoderFactory factory)
    {
        s_DecoderFactory = std::move(factory);
    }

    void UIVideo::SetSource(const std::string& path)
    {
        if (m_Source == path && (m_Decoder || path.empty()))
            return;
        m_Source = path;
        m_Decoder.reset();
        m_FrameTexId = kInvalidTextureID;
        if (!path.empty() && s_DecoderFactory)
        {
            auto dec = s_DecoderFactory();
            if (dec && dec->Open(path, Loop))
                m_Decoder = std::move(dec);
        }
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
        if (!Playing)
            return;
        m_Phase += dt;
        if (m_Phase > 628.31853f)
            m_Phase -= 628.31853f;

        if (m_Decoder)
        {
            std::vector<uint8_t> rgba;
            uint32_t w = 0, h = 0;
            if (m_Decoder->Advance(dt, rgba, w, h) && !rgba.empty() && w > 0 && h > 0)
            {
                m_FrameTexId = UIImage::UploadTextureRGBA8(w, h, rgba.data(), true);
                m_FrameSize = { static_cast<float>(w), static_cast<float>(h) };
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

        if (m_PosterTexId == kInvalidTextureID && !m_Poster.empty())
        {
            uint32_t w = 0, h = 0;
            if (UIImage::LoadTexturePath(m_Poster, m_PosterTexId, w, h))
                m_PosterSize = { static_cast<float>(w), static_cast<float>(h) };
        }

        const UITextureID activeTex = (m_FrameTexId != kInvalidTextureID) ? m_FrameTexId : m_PosterTexId;
        const UICornerRadius cr = InlineStyle.CornerRadius.value_or(UICornerRadius::All(0.0f));
        const glm::vec4 rad = cr.ToVec4();

        if (activeTex != kInvalidTextureID)
        {
            drawList.AddTexturedQuad(b.Min, b.Max, activeTex, { 0.0f, 0.0f }, { 1.0f, 1.0f }, Tint, rad, BlurRadius);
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
        h(m_Source, m_Poster, Loop, Playing, AmbientSmokeFallback, Tint, static_cast<uint8_t>(Stretch), m_FrameTexId, m_PosterTexId, phaseTick);
    }
}

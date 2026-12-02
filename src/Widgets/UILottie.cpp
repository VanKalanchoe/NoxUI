#include "NoxUI/Widgets/UILottie.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

#include "NoxUI/Core/UIStateHash.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UISvg.h"

#ifdef NOXUI_HAS_THORVG
#include <thorvg.h>
#endif

namespace NoxUI
{
    struct UILottie::Impl
    {
#ifdef NOXUI_HAS_THORVG
        tvg::Animation* Anim = nullptr;
        tvg::SwCanvas* Canvas = nullptr;
        std::vector<uint32_t> TargetBuf;
        uint32_t CanvasW = 0;
        uint32_t CanvasH = 0;

        ~Impl()
        {
            if (Canvas)
            {
                Canvas->remove();
                delete Canvas;
                Canvas = nullptr;
            }
            if (Anim)
            {
                delete Anim;
                Anim = nullptr;
            }
        }
#endif
    };

    UILottie::UILottie(std::string src)
        : m_Impl(std::make_unique<Impl>())
    {
        StyleClass = "Surface";
        DrawBackground = false;
        HitTestMode = UIHitTestMode::PassThrough;
        if (!src.empty())
            SetSource(src);
    }

    UILottie::~UILottie()
    {
        ReleaseRuntime();
    }

    void UILottie::ReleaseRuntime()
    {
        if (m_TextureId != kInvalidTextureID)
        {
            UIImage::DestroyTexture(m_TextureId);
            m_TextureId = kInvalidTextureID;
        }
        m_TexW = 0;
        m_TexH = 0;
        m_Impl = std::make_unique<Impl>();
        m_TotalFrames = 0.0f;
        m_Duration = 0.0f;
        m_CurrentFrame = 0.0f;
        m_LastRenderedFrame = -1.0f;
        m_Reversing = false;
    }

    void UILottie::SetSource(const std::string& path)
    {
        if (m_Source == path && m_LoadAttempted)
            return;
        m_Source = path;
        m_InlineJson.clear();
        m_LoadAttempted = false;
        ReleaseRuntime();
        if (!m_Source.empty())
            EnsureLoaded();
    }

    bool UILottie::SetJsonString(std::string_view lottieJson)
    {
        m_Source.clear();
        m_InlineJson = std::string(lottieJson);
        m_LoadAttempted = false;
        ReleaseRuntime();
        EnsureLoaded();
        return IsLoaded();
    }

    bool UILottie::IsLoaded() const
    {
#ifdef NOXUI_HAS_THORVG
        return m_Impl && m_Impl->Anim != nullptr && m_TotalFrames > 0.0f;
#else
        return false;
#endif
    }

    void UILottie::SetProgress(float normalized01)
    {
        EnsureLoaded();
        const float t = std::clamp(normalized01, 0.0f, 1.0f);
        if (m_TotalFrames > 1.0f)
            m_CurrentFrame = t * (m_TotalFrames - 1.0f);
        else
            m_CurrentFrame = 0.0f;
    }

    float UILottie::GetProgress() const
    {
        if (m_TotalFrames <= 1.0f)
            return 0.0f;
        return std::clamp(m_CurrentFrame / (m_TotalFrames - 1.0f), 0.0f, 1.0f);
    }

    void UILottie::EnsureLoaded()
    {
        if (m_LoadAttempted)
            return;
        m_LoadAttempted = true;

#ifdef NOXUI_HAS_THORVG
        if (!UISvg::EnsureThorVGInitialized())
            return;

        std::string payload = m_InlineJson;
        std::string rpath;
        if (payload.empty() && !m_Source.empty())
        {
            if (s_BytesLoader && s_BytesLoader(m_Source, payload) && !payload.empty())
            {
                // Loaded directly from host VFS / packed archive.
            }
            else
            {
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
                std::ifstream in(resolved, std::ios::binary);
                if (!in)
                    return;
                std::ostringstream ss;
                ss << in.rdbuf();
                payload = ss.str();
                rpath = resolved.parent_path().string();
            }
        }
        if (payload.empty())
            return;

        auto* anim = tvg::Animation::gen();
        if (!anim)
            return;
        auto* pic = anim->picture();
        if (!pic || pic->load(payload.data(), static_cast<uint32_t>(payload.size()), "lottie+json",
                              rpath.empty() ? nullptr : rpath.c_str(), true) != tvg::Result::Success)
        {
            delete anim;
            return;
        }

        float vw = 0.0f, vh = 0.0f;
        pic->size(&vw, &vh);
        if (vw > 0.0f && vh > 0.0f)
            m_NativeSize = { vw, vh };

        m_Impl->Anim = anim;
        m_TotalFrames = std::max(1.0f, anim->totalFrame());
        m_Duration = std::max(0.01f, anim->duration());
        m_CurrentFrame = 0.0f;
        m_LastRenderedFrame = -1.0f;
#endif
    }

    bool UILottie::RenderFrameToPixels(float frameNo, std::vector<uint8_t>& outRgba8, uint32_t& outW, uint32_t& outH)
    {
#ifdef NOXUI_HAS_THORVG
        if (!m_Impl || !m_Impl->Anim)
            return false;
        auto* pic = m_Impl->Anim->picture();
        if (!pic)
            return false;

        const uint32_t maxDim = std::clamp(RenderResolution, 16u, 1024u);
        const float aspect = (m_NativeSize.y > 0.0f) ? (m_NativeSize.x / m_NativeSize.y) : 1.0f;
        const uint32_t targetW = aspect >= 1.0f ? maxDim : std::max(1u, static_cast<uint32_t>(std::round(maxDim * aspect)));
        const uint32_t targetH = aspect >= 1.0f ? std::max(1u, static_cast<uint32_t>(std::round(maxDim / std::max(aspect, 1e-3f)))) : maxDim;

        if (!m_Impl->Canvas || m_Impl->CanvasW != targetW || m_Impl->CanvasH != targetH)
        {
            if (m_Impl->Canvas)
            {
                m_Impl->Canvas->remove();
                delete m_Impl->Canvas;
                m_Impl->Canvas = nullptr;
            }
            m_Impl->Canvas = tvg::SwCanvas::gen();
            if (!m_Impl->Canvas)
                return false;
            m_Impl->TargetBuf.assign(static_cast<size_t>(targetW) * targetH, 0u);
            if (m_Impl->Canvas->target(m_Impl->TargetBuf.data(), targetW, targetW, targetH, tvg::ColorSpace::ABGR8888S) != tvg::Result::Success)
                return false;
            pic->size(static_cast<float>(targetW), static_cast<float>(targetH));
            pic->ref(); // Animation owns picture; retain ref so Canvas doesn't double-free on remove/dtor
            if (m_Impl->Canvas->add(pic) != tvg::Result::Success)
            {
                pic->unref(false);
                return false;
            }
            m_Impl->CanvasW = targetW;
            m_Impl->CanvasH = targetH;
        }

        const float clampedFrame = std::clamp(frameNo, 0.0f, std::max(0.0f, m_TotalFrames - 1.0f));
        m_Impl->Anim->frame(clampedFrame);
        m_Impl->Canvas->update();
        m_Impl->Canvas->draw(true);
        m_Impl->Canvas->sync();

        outW = targetW;
        outH = targetH;
        outRgba8.resize(static_cast<size_t>(targetW) * targetH * 4u);
        std::memcpy(outRgba8.data(), m_Impl->TargetBuf.data(), outRgba8.size());
        return true;
#else
        (void)frameNo; (void)outRgba8; (void)outW; (void)outH;
        return false;
#endif
    }

    void UILottie::OnUpdate(float dt)
    {
        UIElement::OnUpdate(dt);
        if (!m_LoadAttempted && (!m_Source.empty() || !m_InlineJson.empty()))
            EnsureLoaded();

        if (!IsLoaded())
            return;

        if (Playing && m_Duration > 0.0f && m_TotalFrames > 1.0f)
        {
            const float fps = m_TotalFrames / m_Duration;
            const float step = dt * fps * std::max(0.0f, Speed);
            const float maxF = m_TotalFrames - 1.0f;
            if (AutoReverse)
            {
                m_CurrentFrame += m_Reversing ? -step : step;
                if (m_CurrentFrame >= maxF)
                {
                    m_CurrentFrame = std::max(0.0f, 2.0f * maxF - m_CurrentFrame);
                    m_Reversing = true;
                }
                else if (m_CurrentFrame <= 0.0f)
                {
                    if (Loop)
                    {
                        m_CurrentFrame = std::min(maxF, -m_CurrentFrame);
                        m_Reversing = false;
                    }
                    else
                    {
                        m_CurrentFrame = 0.0f;
                        m_Reversing = false;
                        Playing = false;
                    }
                }
            }
            else
            {
                m_CurrentFrame += step;
                if (m_CurrentFrame >= maxF)
                {
                    if (Loop)
                        m_CurrentFrame = std::fmod(m_CurrentFrame, m_TotalFrames);
                    else
                    {
                        m_CurrentFrame = maxF;
                        Playing = false;
                    }
                }
            }
        }
    }

    UIVec2 UILottie::ComputeDesiredSize()
    {
        return m_NativeSize;
    }

    void UILottie::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);
        if (!m_LoadAttempted && (!m_Source.empty() || !m_InlineJson.empty()))
            EnsureLoaded();

        if (IsLoaded() && (m_TextureId == kInvalidTextureID || std::abs(m_CurrentFrame - m_LastRenderedFrame) >= 0.02f))
        {
            uint32_t w = 0, h = 0;
            if (RenderFrameToPixels(m_CurrentFrame, m_PixelBuf, w, h))
            {
                if (m_TextureId != kInvalidTextureID && m_TexW == w && m_TexH == h)
                {
                    UIImage::UpdateTextureRGBA8(m_TextureId, w, h, m_PixelBuf.data());
                }
                else
                {
                    if (m_TextureId != kInvalidTextureID)
                        UIImage::DestroyTexture(m_TextureId);
                    m_TextureId = UIImage::UploadTextureRGBA8(w, h, m_PixelBuf.data(), true);
                    m_TexW = w;
                    m_TexH = h;
                }
                m_LastRenderedFrame = m_CurrentFrame;
            }
        }

        if (m_TextureId == kInvalidTextureID)
            return;

        const UIRect& b = GetBounds();
        if (b.Width() <= 0.0f || b.Height() <= 0.0f)
            return;

        glm::vec2 drawMin = b.Min;
        glm::vec2 drawMax = b.Max;
        glm::vec2 uvMin{ 0.0f, 0.0f };
        glm::vec2 uvMax{ 1.0f, 1.0f };

        if (m_TexW > 0 && m_TexH > 0)
        {
            const float boxW = b.Width();
            const float boxH = b.Height();
            const float srcW = static_cast<float>(m_TexW);
            const float srcH = static_cast<float>(m_TexH);
            if (Stretch == UIImageStretch::Uniform)
            {
                const float s = std::min(boxW / srcW, boxH / srcH);
                const float w = srcW * s;
                const float h = srcH * s;
                drawMin = b.Min + glm::vec2((boxW - w) * 0.5f, (boxH - h) * 0.5f);
                drawMax = drawMin + glm::vec2(w, h);
            }
            else if (Stretch == UIImageStretch::UniformToFill)
            {
                const float s = std::max(boxW / srcW, boxH / srcH);
                const float visW = boxW / (srcW * s);
                const float visH = boxH / (srcH * s);
                uvMin = { (1.0f - visW) * 0.5f, (1.0f - visH) * 0.5f };
                uvMax = { 1.0f - uvMin.x, 1.0f - uvMin.y };
            }
        }

        drawList.AddTexturedQuad(drawMin, drawMax, m_TextureId, uvMin, uvMax, Tint, CornerRadius.ToVec4(), BlurRadius);
    }

    void UILottie::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(m_Source, Playing, Loop, AutoReverse, Speed, RenderResolution, Tint, CornerRadius, Stretch,
          m_CurrentFrame, m_TextureId, m_TexW, m_TexH);
    }
}

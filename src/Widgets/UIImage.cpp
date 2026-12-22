#include "NoxUI/Widgets/UIImage.h"

#include <algorithm>

#include "NoxUI/Rendering/UIDrawList.h"

namespace NoxUI
{
    UIImage::UIImage(UITextureID textureId, const UIVec2& desiredSize)
        : TextureId(textureId)
        , m_Desired(desiredSize)
    {
        StyleClass = "Surface";
        DrawBackground = false;
        HitTestMode = UIHitTestMode::PassThrough;
    }

    void UIImage::SetTextureLoader(TextureLoadCallback loader)
    {
        s_TextureLoader = std::move(loader);
    }

    bool UIImage::LoadTexturePath(const std::string& path, UITextureID& outId, uint32_t& outW, uint32_t& outH)
    {
        if (path.empty() || !s_TextureLoader)
            return false;
        return s_TextureLoader(path, outId, outW, outH) && outId != kInvalidTextureID;
    }

    void UIImage::SetTextureUploader(TextureUploadCallback uploader)
    {
        s_TextureUploader = std::move(uploader);
    }

    UITextureID UIImage::UploadTextureRGBA8(uint32_t width, uint32_t height, const void* rgba8Pixels, bool srgb)
    {
        if (!s_TextureUploader || width == 0 || height == 0 || !rgba8Pixels)
            return kInvalidTextureID;
        return s_TextureUploader(width, height, rgba8Pixels, srgb);
    }

    void UIImage::SetTextureUpdater(TextureUpdateCallback updater)
    {
        s_TextureUpdater = std::move(updater);
    }

    bool UIImage::UpdateTextureRGBA8(UITextureID id, uint32_t width, uint32_t height, const void* rgba8Pixels)
    {
        if (!s_TextureUpdater || id == kInvalidTextureID || width == 0 || height == 0 || !rgba8Pixels)
            return false;
        return s_TextureUpdater(id, width, height, rgba8Pixels);
    }

    void UIImage::SetTextureDestroyer(TextureDestroyCallback destroyer)
    {
        s_TextureDestroyer = std::move(destroyer);
    }

    void UIImage::DestroyTexture(UITextureID id)
    {
        if (s_TextureDestroyer && id != kInvalidTextureID)
            s_TextureDestroyer(id);
    }

    void UIImage::SetSource(const std::string& path)
    {
        m_Source = path;
        if (path.empty())
        {
            TextureId = kInvalidTextureID;
            SourceSize = { 0.0f, 0.0f };
            return;
        }
        if (s_TextureLoader)
        {
            UITextureID id = kInvalidTextureID;
            uint32_t w = 0, h = 0;
            if (s_TextureLoader(path, id, w, h) && id != kInvalidTextureID)
            {
                TextureId = id;
                SourceSize = { static_cast<float>(w), static_cast<float>(h) };
                if (w > 0 && h > 0)
                    m_Desired = SourceSize;
            }
        }
    }

    float UIImage::ComputeHeightForWidth(float width)
    {
        if (HeightMode == UISizeMode::Fixed)
            return FixedSize.y;
        const float ar = AspectRatio > 0.0f ? AspectRatio
            : (SourceSize.x > 0.0f && SourceSize.y > 0.0f ? SourceSize.x / SourceSize.y : 0.0f);
        if (ar > 0.0f && width > 0.0f)
            return width / ar;
        return m_Desired.y;
    }

    UIVec2 UIImage::ComputeDesiredSize()
    {
        if (AspectRatio > 0.0f && m_Desired.x > 0.0f)
            return { m_Desired.x, m_Desired.x / AspectRatio };
        return m_Desired;
    }

    void UIImage::OnPaint(UIDrawList& drawList, const UITheme& theme)
    {
        UIElement::OnPaint(drawList, theme);

        // Late-load texture if loader was attached after XML parse.
        if (TextureId == kInvalidTextureID && !m_Source.empty() && s_TextureLoader)
        {
            UITextureID id = kInvalidTextureID;
            uint32_t w = 0, h = 0;
            if (s_TextureLoader(m_Source, id, w, h) && id != kInvalidTextureID)
            {
                TextureId = id;
                SourceSize = { static_cast<float>(w), static_cast<float>(h) };
            }
        }

        UIRect b = GetBounds();
        UIVec2 uv0 = UVMin;
        UIVec2 uv1 = UVMax;

        // The part shown: the region of the picture, else the whole.
        const bool hasRegion = Region.z > 0.0f && Region.w > 0.0f && SourceSize.x > 0.0f && SourceSize.y > 0.0f;
        const UIVec2 shownSize = hasRegion ? UIVec2{ Region.z, Region.w } : SourceSize;
        if (hasRegion)
        {
            uv0 = UIVec2{ Region.x, Region.y } / SourceSize;
            uv1 = uv0 + shownSize / SourceSize;
        }

        const float effectiveAr = AspectRatio > 0.0f ? AspectRatio
            : (shownSize.x > 0.0f && shownSize.y > 0.0f ? shownSize.x / shownSize.y : 0.0f);

        if (b.Width() > 0.0f && b.Height() > 0.0f)
        {
            const float boxW = b.Width();
            const float boxH = b.Height();
            const float boxAr = boxW / boxH;

            if (Stretch == UIImageStretch::Uniform && effectiveAr > 0.0f)
            {
                if (boxAr > effectiveAr)
                {
                    const float fitW = boxH * effectiveAr;
                    const float inset = (boxW - fitW) * 0.5f;
                    b.Min.x += inset;
                    b.Max.x -= inset;
                }
                else if (boxAr < effectiveAr)
                {
                    const float fitH = boxW / effectiveAr;
                    const float inset = (boxH - fitH) * 0.5f;
                    b.Min.y += inset;
                    b.Max.y -= inset;
                }
            }
            else if (Stretch == UIImageStretch::UniformToFill && effectiveAr > 0.0f)
            {
                // CSS object-fit: cover — crop UVs symmetrically so image fills bounds with zero distortion.
                const UIVec2 uvSpan = uv1 - uv0;
                if (boxAr > effectiveAr)
                {
                    const float keepFrac = effectiveAr / boxAr;
                    const float crop = (1.0f - keepFrac) * 0.5f * uvSpan.y;
                    uv0.y += crop;
                    uv1.y -= crop;
                }
                else if (boxAr < effectiveAr)
                {
                    const float keepFrac = boxAr / effectiveAr;
                    const float crop = (1.0f - keepFrac) * 0.5f * uvSpan.x;
                    uv0.x += crop;
                    uv1.x -= crop;
                }
            }
            else if (Stretch == UIImageStretch::None && shownSize.x > 0.0f && shownSize.y > 0.0f)
            {
                const UIVec2 c = b.Center();
                b.Min = c - shownSize * 0.5f;
                b.Max = c + shownSize * 0.5f;
            }
        }

        const UICornerRadius cr = InlineStyle.CornerRadius.value_or(CornerRadiusFromStyle ? GetStyle().CornerRadius : CornerRadius);
        const glm::vec4 radVec{ cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft };

        if (TextureId != kInvalidTextureID)
        {
            if (Stretch == UIImageStretch::Fill && (Slice.Horizontal() > 0.0f || Slice.Vertical() > 0.0f))
                drawList.AddImage(b.Min, b.Max, TextureId, SourceSize, Region, Slice, Nearest, Tint, radVec, BlurRadius);
            else
                drawList.AddTexturedQuad(b.Min, b.Max, TextureId, uv0, uv1, Tint, radVec, BlurRadius, Nearest);
        }
        else
        {
            drawList.AddRoundedRect(
                b.Min,
                b.Max,
                theme.GetToken("Surface0", { 0.114f, 0.122f, 0.141f, 1.0f }),
                radVec,
                1.0f,
                theme.GetToken("Border", { 0.204f, 0.216f, 0.255f, 1.0f })
            );
        }
    }

    void UIImage::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
        h(m_Source, TextureId, UVMin, UVMax, Tint, CornerRadius, CornerRadiusFromStyle, static_cast<uint8_t>(Stretch), AspectRatio, SourceSize, m_Desired, Region, Slice, Nearest);
    }
}

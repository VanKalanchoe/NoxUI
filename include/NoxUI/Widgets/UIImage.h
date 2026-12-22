#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "NoxUI/Core/UIElement.h"

namespace NoxUI
{
    enum class UIImageStretch : uint8_t
    {
        Fill = 0,          // Stretch to fill bounds (may change aspect)
        Uniform,           // Preserve aspect ratio, fit entirely inside bounds (contain)
        UniformToFill,     // Preserve aspect ratio, fill bounds & crop excess UVs (cover)
        None               // Draw at native SourceSize centered
    };

    // Retained bitmap image widget displaying a GPU texture handle or asset path (Src="assets/...")
    // with WPF/Noesis Stretch modes, UV cropping, rounded corners, and tint.
    class UIImage : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIImage)
        explicit UIImage(UITextureID textureId = kInvalidTextureID, const UIVec2& desiredSize = { 64.0f, 64.0f });

        void SetSource(const std::string& path);
        const std::string& GetSource() const { return m_Source; }

        using TextureLoadCallback = std::function<bool(const std::string& path, UITextureID& outId, uint32_t& outW, uint32_t& outH)>;
        static void SetTextureLoader(TextureLoadCallback loader);
        static bool LoadTexturePath(const std::string& path, UITextureID& outId, uint32_t& outW, uint32_t& outH);

        using TextureUploadCallback = std::function<UITextureID(uint32_t width, uint32_t height, const void* rgba8Pixels, bool srgb)>;
        static void SetTextureUploader(TextureUploadCallback uploader);
        static UITextureID UploadTextureRGBA8(uint32_t width, uint32_t height, const void* rgba8Pixels, bool srgb = true);

        using TextureUpdateCallback = std::function<bool(UITextureID id, uint32_t width, uint32_t height, const void* rgba8Pixels)>;
        static void SetTextureUpdater(TextureUpdateCallback updater);
        static bool UpdateTextureRGBA8(UITextureID id, uint32_t width, uint32_t height, const void* rgba8Pixels);

        using TextureDestroyCallback = std::function<void(UITextureID id)>;
        static void SetTextureDestroyer(TextureDestroyCallback destroyer);
        static void DestroyTexture(UITextureID id);

        UITextureID TextureId = kInvalidTextureID;
        UIVec2 UVMin{ 0.0f, 0.0f };
        UIVec2 UVMax{ 1.0f, 1.0f };
        UIColor Tint{ 1.0f, 1.0f, 1.0f, 1.0f };
        UICornerRadius CornerRadius = UICornerRadius::All(0.0f);
        // The corners come from the style (`corner_radius` of the image's StyleClass) instead of CornerRadius: a picture at the top
        // of a card rounds its top corners like the card (a project's picture in the Project Manager).
        bool CornerRadiusFromStyle = false;
        UIImageStretch Stretch = UIImageStretch::Uniform;
        float AspectRatio = 0.0f; // > 0 preserves width / height ratio on auto-sizing and paint
        UIVec2 SourceSize{ 0.0f, 0.0f };
        glm::vec4 Region{ 0.0f };  // x, y, width, height in texels: a part of the picture (an atlas); width 0: UVMin .. UVMax
        UIThickness Slice;         // nine-slice (with Stretch Fill): corners of this many texels keep their size
        bool Nearest = false;      // hard texels (pixel art)

    protected:
        float ComputeHeightForWidth(float width) override;
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        std::string m_Source;
        UIVec2 m_Desired{ 64.0f, 64.0f };
        inline static TextureLoadCallback s_TextureLoader;
        inline static TextureUploadCallback s_TextureUploader;
        inline static TextureUpdateCallback s_TextureUpdater;
        inline static TextureDestroyCallback s_TextureDestroyer;
    };
}

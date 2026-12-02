#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Widgets/UIImage.h"

namespace NoxUI
{
    // Declarative <Lottie> vector animation widget powered by ThorVG (MIT).
    // Loads Lottie .json animations (file path or inline JSON string) and streams smooth,
    // resolution-independent SIMD-rasterized frames into a reusable GPU texture.
    class UILottie : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UILottie)
        explicit UILottie(std::string src = {});
        ~UILottie() override;

        void SetSource(const std::string& path);
        const std::string& GetSource() const { return m_Source; }

        bool SetJsonString(std::string_view lottieJson);

        bool IsLoaded() const;
        float GetTotalFrames() const { return m_TotalFrames; }
        float GetDuration() const { return m_Duration; }
        float GetCurrentFrame() const { return m_CurrentFrame; }

        void SetProgress(float normalized01);
        float GetProgress() const;

        using PathResolver = std::function<std::filesystem::path(const std::filesystem::path&)>;
        static void SetPathResolver(PathResolver resolver) { s_PathResolver = std::move(resolver); }

        using BytesLoader = std::function<bool(const std::string& path, std::string& outBytes)>;
        static void SetBytesLoader(BytesLoader loader) { s_BytesLoader = std::move(loader); }

        bool Playing = true;
        bool Loop = true;
        bool AutoReverse = false;
        float Speed = 1.0f;
        uint32_t RenderResolution = 256;
        UIColor Tint{ 1.0f, 1.0f, 1.0f, 1.0f };
        UICornerRadius CornerRadius = UICornerRadius::All(0.0f);
        UIImageStretch Stretch = UIImageStretch::Uniform;

    protected:
        void OnUpdate(float dt) override;
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        void EnsureLoaded();
        bool RenderFrameToPixels(float frameNo, std::vector<uint8_t>& outRgba8, uint32_t& outW, uint32_t& outH);
        void ReleaseRuntime();

        struct Impl;
        std::unique_ptr<Impl> m_Impl;

        std::string m_Source;
        std::string m_InlineJson;
        bool m_LoadAttempted = false;
        bool m_Reversing = false;
        float m_TotalFrames = 0.0f;
        float m_Duration = 0.0f;
        float m_CurrentFrame = 0.0f;
        float m_LastRenderedFrame = -1.0f;
        UIVec2 m_NativeSize{ 128.0f, 128.0f };

        UITextureID m_TextureId = kInvalidTextureID;
        uint32_t m_TexW = 0;
        uint32_t m_TexH = 0;
        std::vector<uint8_t> m_PixelBuf;

        inline static PathResolver s_PathResolver;
        inline static BytesLoader s_BytesLoader;
    };
}

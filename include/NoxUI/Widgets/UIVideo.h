#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Widgets/UIImage.h"

namespace NoxUI
{
    // Pluggable cross-platform video decoder interface (connect FFmpeg / WMF / AVFoundation / MediaCodec / dav1d here).
    class IUIVideoDecoder
    {
    public:
        virtual ~IUIVideoDecoder() = default;
        virtual bool Open(const std::string& path, bool loop) = 0;
        virtual bool Advance(float dt, std::vector<uint8_t>& outRgba8, uint32_t& outW, uint32_t& outH) = 0;
        virtual void Reset() = 0;
    };

    // Declarative <Video> widget supporting:
    //  1. Pluggable native video decoder via UIVideo::SetDecoderFactory(...) with reusable GPU texture streaming
    //  2. Static Poster image fallback (Poster="...")
    //  3. Built-in animated procedural ambient mist fallback when playing an undecoded video with no poster
    class UIVideo : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIVideo)
        explicit UIVideo(std::string src = {});
        ~UIVideo() override;

        using DecoderFactory = std::function<std::unique_ptr<IUIVideoDecoder>()>;
        static void SetDecoderFactory(DecoderFactory factory);

        using PathResolver = std::function<std::filesystem::path(const std::filesystem::path&)>;
        static void SetPathResolver(PathResolver resolver) { s_PathResolver = std::move(resolver); }

        void SetSource(const std::string& path);
        const std::string& GetSource() const { return m_Source; }

        void SetPoster(const std::string& path);
        const std::string& GetPoster() const { return m_Poster; }

        bool IsDecoded() const { return m_Decoder != nullptr; }
        uint64_t GetDecodedFrameCount() const { return m_DecodedFrames; }

        bool Loop = true;
        bool Playing = true;
        bool AmbientSmokeFallback = true;
        UIColor Tint{ 1.0f, 1.0f, 1.0f, 1.0f };
        UIImageStretch Stretch = UIImageStretch::UniformToFill;

    protected:
        void OnUpdate(float dt) override;
        UIVec2 ComputeDesiredSize() override;
        void OnPaint(UIDrawList& drawList, const UITheme& theme) override;

    private:
        void EnsureOpened();
        void ReleaseVideoResources();

        std::string m_Source;
        std::string m_Poster;
        UITextureID m_PosterTexId = kInvalidTextureID;
        UIVec2 m_PosterSize{ 0.0f, 0.0f };
        std::unique_ptr<IUIVideoDecoder> m_Decoder;
        bool m_OpenAttempted = false;
        UITextureID m_FrameTexId = kInvalidTextureID;
        uint32_t m_FrameTexW = 0;
        uint32_t m_FrameTexH = 0;
        UIVec2 m_FrameSize{ 0.0f, 0.0f };
        std::vector<uint8_t> m_FramePixels;
        uint64_t m_DecodedFrames = 0;
        float m_Phase = 0.0f;

        inline static DecoderFactory s_DecoderFactory;
        inline static PathResolver s_PathResolver;
    };
}

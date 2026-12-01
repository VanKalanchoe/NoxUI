#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "NoxUI/Core/UIElement.h"
#include "NoxUI/Widgets/UIImage.h"

namespace NoxUI
{
    // Pluggable cross-platform video decoder interface (connect WMF/AVFoundation/FFmpeg/NoxRHI video extension here).
    class IUIVideoDecoder
    {
    public:
        virtual ~IUIVideoDecoder() = default;
        virtual bool Open(const std::string& path, bool loop) = 0;
        virtual bool Advance(float dt, std::vector<uint8_t>& outRgba8, uint32_t& outW, uint32_t& outH) = 0;
        virtual void Reset() = 0;
    };

    // Declarative <Video> widget supporting:
    //  1. Pluggable native video decoder via UIVideo::SetDecoderFactory(...)
    //  2. Static Poster image fallback (Poster="...")
    //  3. Built-in animated procedural ambient mist fallback when playing an undecoded .mp4/.webm with no poster
    class UIVideo : public UIElement
    {
    public:
        NOXUI_STATE_HASH(UIVideo)
        explicit UIVideo(std::string src = {});

        using DecoderFactory = std::function<std::unique_ptr<IUIVideoDecoder>()>;
        static void SetDecoderFactory(DecoderFactory factory);

        void SetSource(const std::string& path);
        const std::string& GetSource() const { return m_Source; }

        void SetPoster(const std::string& path);
        const std::string& GetPoster() const { return m_Poster; }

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
        std::string m_Source;
        std::string m_Poster;
        UITextureID m_PosterTexId = kInvalidTextureID;
        UIVec2 m_PosterSize{ 0.0f, 0.0f };
        std::unique_ptr<IUIVideoDecoder> m_Decoder;
        UITextureID m_FrameTexId = kInvalidTextureID;
        UIVec2 m_FrameSize{ 0.0f, 0.0f };
        float m_Phase = 0.0f;

        inline static DecoderFactory s_DecoderFactory;
    };
}

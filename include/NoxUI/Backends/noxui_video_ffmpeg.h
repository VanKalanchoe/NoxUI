#pragma once

// =============================================================================
// NoxUI Optional Video Backend — FFmpeg (LGPL v2.1+ dynamic-link compatible)
// =============================================================================
// Header-only backend (same pattern as noxui_impl_sdl3.h / noxui_impl_noxrhi.h).
// Keeps NoxUI::Core 100% MIT / zero-LGPL while enabling full cross-platform
// video playback (.mp4 H.264/HEVC/AV1, .webm VP8/VP9/AV1 including RGBA alpha,
// .mkv, .mov, .gif, .webp) with multi-threaded decoding and seamless looping.
//
// Usage:
//   #include "NoxUI/Backends/noxui_video_ffmpeg.h"
//   NoxUI_VideoFFmpeg_Init();        // Registers decoder factory on NoxUI::UIVideo
//   ...
//   NoxUI_VideoFFmpeg_Shutdown();    // Clears decoder factory on shutdown
// =============================================================================

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "NoxUI/Widgets/UIVideo.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libswscale/swscale.h>
}

namespace NoxUI::Detail
{
    class UIVideoDecoderFFmpeg final : public IUIVideoDecoder
    {
    public:
        explicit UIVideoDecoderFFmpeg(uint32_t maxDim = 1920u)
            : m_MaxDim(std::clamp(maxDim, 64u, 4096u))
        {
        }

        ~UIVideoDecoderFFmpeg() override
        {
            Close();
        }

        bool Open(const std::string& path, bool loop) override
        {
            Close();
            m_Loop = loop;
            if (path.empty())
                return false;

            if (avformat_open_input(&m_FmtCtx, path.c_str(), nullptr, nullptr) < 0)
            {
                Close();
                return false;
            }
            if (avformat_find_stream_info(m_FmtCtx, nullptr) < 0)
            {
                Close();
                return false;
            }

            const AVCodec* codec = nullptr;
            m_VideoStreamIdx = av_find_best_stream(m_FmtCtx, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
            if (m_VideoStreamIdx < 0 || !codec)
            {
                Close();
                return false;
            }

            AVStream* stream = m_FmtCtx->streams[m_VideoStreamIdx];
            m_CodecCtx = avcodec_alloc_context3(codec);
            if (!m_CodecCtx)
            {
                Close();
                return false;
            }
            if (avcodec_parameters_to_context(m_CodecCtx, stream->codecpar) < 0)
            {
                Close();
                return false;
            }

            // Enable multi-threaded frame + slice decoding for smooth 1080p/60fps playback.
            m_CodecCtx->thread_count = 0;
            m_CodecCtx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;

            if (avcodec_open2(m_CodecCtx, codec, nullptr) < 0)
            {
                Close();
                return false;
            }

            m_Frame = av_frame_alloc();
            m_Packet = av_packet_alloc();
            if (!m_Frame || !m_Packet)
            {
                Close();
                return false;
            }

            m_TimeBase = av_q2d(stream->time_base);
            AVRational fr = av_guess_frame_rate(m_FmtCtx, stream, nullptr);
            if (fr.num > 0 && fr.den > 0)
                m_FrameDuration = 1.0 / av_q2d(fr);
            else
                m_FrameDuration = 1.0 / 30.0;

            m_Clock = 0.0;
            m_LastFramePts = -1.0;
            m_HasFirstFrame = false;
            m_Eof = false;
            return true;
        }

        void Reset() override
        {
            if (!m_FmtCtx || !m_CodecCtx || m_VideoStreamIdx < 0)
                return;
            av_seek_frame(m_FmtCtx, m_VideoStreamIdx, 0, AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(m_CodecCtx);
            m_Clock = 0.0;
            m_LastFramePts = -1.0;
            m_HasFirstFrame = false;
            m_Eof = false;
        }

        bool Advance(float dt, std::vector<uint8_t>& outRgba8, uint32_t& outW, uint32_t& outH) override
        {
            if (!m_FmtCtx || !m_CodecCtx || !m_Frame || !m_Packet)
                return false;

            // Clamp large frame spikes (e.g. window drag or breakpoint pause) to avoid burning CPU catching up.
            const double safeDt = std::clamp(static_cast<double>(dt), 0.0, 0.1);
            if (m_HasFirstFrame)
                m_Clock += safeDt;

            if (m_HasFirstFrame && m_LastFramePts >= 0.0 && (m_Clock < m_LastFramePts + m_FrameDuration * 0.5))
                return false;

            bool produced = false;
            // Cap catch-up decode steps per UI tick to prevent frame-time spikes on slow hardware.
            for (int step = 0; step < 6; ++step)
            {
                if (!DecodeNextFrame())
                {
                    if (m_Loop && m_Eof)
                    {
                        Reset();
                        if (!DecodeNextFrame())
                            break;
                    }
                    else
                    {
                        break;
                    }
                }

                double ptsSec = -1.0;
                if (m_Frame->best_effort_timestamp != AV_NOPTS_VALUE && m_TimeBase > 0.0)
                    ptsSec = static_cast<double>(m_Frame->best_effort_timestamp) * m_TimeBase;
                else
                    ptsSec = m_HasFirstFrame ? (m_LastFramePts + m_FrameDuration) : 0.0;

                if (!m_HasFirstFrame)
                {
                    m_HasFirstFrame = true;
                    m_Clock = ptsSec;
                }
                m_LastFramePts = ptsSec;
                produced = true;

                if (ptsSec + m_FrameDuration * 0.5 >= m_Clock)
                    break;
            }

            if (!produced || m_Frame->width <= 0 || m_Frame->height <= 0)
                return false;

            return ConvertCurrentFrameToRgba(outRgba8, outW, outH);
        }

    private:
        bool DecodeNextFrame()
        {
            while (true)
            {
                int ret = avcodec_receive_frame(m_CodecCtx, m_Frame);
                if (ret == 0)
                    return true;
                if (ret == AVERROR_EOF)
                {
                    m_Eof = true;
                    return false;
                }
                if (ret != AVERROR(EAGAIN))
                    return false;

                // Feed packets until decoder produces a frame or reaches EOF.
                bool sentPacket = false;
                while (av_read_frame(m_FmtCtx, m_Packet) >= 0)
                {
                    if (m_Packet->stream_index == m_VideoStreamIdx)
                    {
                        const int sendRet = avcodec_send_packet(m_CodecCtx, m_Packet);
                        av_packet_unref(m_Packet);
                        if (sendRet < 0 && sendRet != AVERROR(EAGAIN))
                            return false;
                        sentPacket = true;
                        break;
                    }
                    av_packet_unref(m_Packet);
                }

                if (!sentPacket)
                {
                    // Flush delayed frames on EOF.
                    avcodec_send_packet(m_CodecCtx, nullptr);
                    ret = avcodec_receive_frame(m_CodecCtx, m_Frame);
                    if (ret == 0)
                        return true;
                    m_Eof = true;
                    return false;
                }
            }
        }

        bool ConvertCurrentFrameToRgba(std::vector<uint8_t>& outRgba8, uint32_t& outW, uint32_t& outH)
        {
            const int srcW = m_Frame->width;
            const int srcH = m_Frame->height;
            const AVPixelFormat srcFmt = static_cast<AVPixelFormat>(m_Frame->format);
            if (srcW <= 0 || srcH <= 0 || srcFmt == AV_PIX_FMT_NONE)
                return false;

            uint32_t dstW = static_cast<uint32_t>(srcW);
            uint32_t dstH = static_cast<uint32_t>(srcH);
            const uint32_t maxSrc = std::max(dstW, dstH);
            if (maxSrc > m_MaxDim)
            {
                const double scale = static_cast<double>(m_MaxDim) / static_cast<double>(maxSrc);
                dstW = std::max(2u, static_cast<uint32_t>(std::lround(dstW * scale)) & ~1u);
                dstH = std::max(2u, static_cast<uint32_t>(std::lround(dstH * scale)) & ~1u);
            }

            if (!m_SwsCtx || m_SwsSrcW != srcW || m_SwsSrcH != srcH || m_SwsSrcFmt != srcFmt ||
                m_SwsDstW != static_cast<int>(dstW) || m_SwsDstH != static_cast<int>(dstH))
            {
                if (m_SwsCtx)
                    sws_freeContext(m_SwsCtx);
                m_SwsCtx = sws_getContext(
                    srcW, srcH, srcFmt,
                    static_cast<int>(dstW), static_cast<int>(dstH), AV_PIX_FMT_RGBA,
                    SWS_BILINEAR, nullptr, nullptr, nullptr);
                if (!m_SwsCtx)
                    return false;
                m_SwsSrcW = srcW;
                m_SwsSrcH = srcH;
                m_SwsSrcFmt = srcFmt;
                m_SwsDstW = static_cast<int>(dstW);
                m_SwsDstH = static_cast<int>(dstH);
            }

            outRgba8.resize(static_cast<size_t>(dstW) * dstH * 4u);
            uint8_t* dstData[4] = { outRgba8.data(), nullptr, nullptr, nullptr };
            int dstLinesize[4] = { static_cast<int>(dstW * 4u), 0, 0, 0 };

            sws_scale(m_SwsCtx, m_Frame->data, m_Frame->linesize, 0, srcH, dstData, dstLinesize);
            outW = dstW;
            outH = dstH;
            return true;
        }

        void Close()
        {
            if (m_SwsCtx) { sws_freeContext(m_SwsCtx); m_SwsCtx = nullptr; }
            if (m_Packet) { av_packet_free(&m_Packet); m_Packet = nullptr; }
            if (m_Frame) { av_frame_free(&m_Frame); m_Frame = nullptr; }
            if (m_CodecCtx) { avcodec_free_context(&m_CodecCtx); m_CodecCtx = nullptr; }
            if (m_FmtCtx) { avformat_close_input(&m_FmtCtx); m_FmtCtx = nullptr; }
            m_VideoStreamIdx = -1;
            m_SwsSrcW = m_SwsSrcH = m_SwsDstW = m_SwsDstH = 0;
            m_SwsSrcFmt = AV_PIX_FMT_NONE;
            m_HasFirstFrame = false;
            m_Eof = false;
        }

        uint32_t m_MaxDim = 1920u;
        bool m_Loop = true;
        AVFormatContext* m_FmtCtx = nullptr;
        AVCodecContext* m_CodecCtx = nullptr;
        AVFrame* m_Frame = nullptr;
        AVPacket* m_Packet = nullptr;
        SwsContext* m_SwsCtx = nullptr;
        int m_VideoStreamIdx = -1;
        int m_SwsSrcW = 0;
        int m_SwsSrcH = 0;
        int m_SwsDstW = 0;
        int m_SwsDstH = 0;
        AVPixelFormat m_SwsSrcFmt = AV_PIX_FMT_NONE;
        double m_TimeBase = 0.0;
        double m_FrameDuration = 1.0 / 30.0;
        double m_Clock = 0.0;
        double m_LastFramePts = -1.0;
        bool m_HasFirstFrame = false;
        bool m_Eof = false;
    };
}

inline void NoxUI_VideoFFmpeg_Init(uint32_t maxResolution = 1920u)
{
    av_log_set_level(AV_LOG_ERROR);
    NoxUI::UIVideo::SetDecoderFactory([maxResolution]() -> std::unique_ptr<NoxUI::IUIVideoDecoder>
    {
        return std::make_unique<NoxUI::Detail::UIVideoDecoderFFmpeg>(maxResolution);
    });
}

inline void NoxUI_VideoFFmpeg_Shutdown()
{
    NoxUI::UIVideo::SetDecoderFactory({});
}

// SPDX-License-Identifier: GPL-3.0
#include "decode_to_ram.h"

#include <cstdint>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace {

// First channel only: the bench material is mono, and mixing down would put a
// second thing between the file and the comparison.
float sample_at(const AVFrame* f, AVSampleFormat fmt, int i, int channels) {
    switch (fmt) {
    case AV_SAMPLE_FMT_FLTP: return reinterpret_cast<const float*>(f->data[0])[i];
    case AV_SAMPLE_FMT_FLT:  return reinterpret_cast<const float*>(f->data[0])[i * channels];
    case AV_SAMPLE_FMT_S16P: return reinterpret_cast<const int16_t*>(f->data[0])[i] / 32768.0f;
    case AV_SAMPLE_FMT_S16:  return reinterpret_cast<const int16_t*>(f->data[0])[i * channels] / 32768.0f;
    case AV_SAMPLE_FMT_S32P: return reinterpret_cast<const int32_t*>(f->data[0])[i] / 2147483648.0f;
    case AV_SAMPLE_FMT_S32:  return reinterpret_cast<const int32_t*>(f->data[0])[i * channels] / 2147483648.0f;
    default: return 0.0f;
    }
}

}  // namespace

bool decode_to_ram(const char* path, DecodedFile& out) {
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path, nullptr, nullptr) != 0) return false;
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return false;
    }
    const int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (idx < 0) {
        avformat_close_input(&fmt);
        return false;
    }
    AVStream* st = fmt->streams[idx];
    const AVCodec* dec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!dec) {
        avformat_close_input(&fmt);
        return false;
    }
    AVCodecContext* ctx = avcodec_alloc_context3(dec);
    avcodec_parameters_to_context(ctx, st->codecpar);
    if (avcodec_open2(ctx, dec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        avformat_close_input(&fmt);
        return false;
    }
    out.rate = ctx->sample_rate;
    out.channels = ctx->ch_layout.nb_channels;

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    while (av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == idx && avcodec_send_packet(ctx, pkt) == 0) {
            while (avcodec_receive_frame(ctx, frame) == 0) {
                for (int i = 0; i < frame->nb_samples; ++i)
                    out.samples.push_back(sample_at(frame, ctx->sample_fmt, i, out.channels));
            }
        }
        av_packet_unref(pkt);
    }
    // Flush: the last frames sit in the decoder until it is told there is no
    // more input. Without this a compressed file loses its tail, which would
    // read as a short derivation and be blamed on the clock.
    if (avcodec_send_packet(ctx, nullptr) == 0) {
        while (avcodec_receive_frame(ctx, frame) == 0) {
            for (int i = 0; i < frame->nb_samples; ++i)
                out.samples.push_back(sample_at(frame, ctx->sample_fmt, i, out.channels));
        }
    }

    av_frame_free(&frame);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    return !out.samples.empty();
}

Resampler::Resampler(int in_rate, int out_rate, int channels) : channels_(channels) {
    if (in_rate == out_rate) return;   // passthrough: no filter, no state
    AVChannelLayout layout;
    av_channel_layout_default(&layout, channels);
    swr_alloc_set_opts2(&swr_, &layout, AV_SAMPLE_FMT_FLTP, out_rate,
                        &layout, AV_SAMPLE_FMT_FLTP, in_rate, 0, nullptr);
    swr_init(swr_);
}

Resampler::~Resampler() {
    if (swr_) swr_free(&swr_);
}

std::size_t Resampler::process(const float* in, std::size_t in_frames, float* out,
                               std::size_t out_cap) {
    if (!swr_) {
        const std::size_t n = in_frames < out_cap ? in_frames : out_cap;
        for (std::size_t i = 0; i < n; ++i) out[i] = in[i];
        return n;
    }
    const std::uint8_t* in_planes[1] = {reinterpret_cast<const std::uint8_t*>(in)};
    std::uint8_t* out_planes[1] = {reinterpret_cast<std::uint8_t*>(out)};
    const int n = swr_convert(swr_, out_planes, static_cast<int>(out_cap),
                              in_planes, static_cast<int>(in_frames));
    return n < 0 ? 0 : static_cast<std::size_t>(n);
}

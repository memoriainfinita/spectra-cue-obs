// SPDX-License-Identifier: GPL-3.0
#include <ffmpeg_audio_source.h>

#include <algorithm>

#include <spectra_host/sample_index.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace spectra::host {

namespace {
constexpr std::size_t kMaxChannels = 8;
}   // namespace

FfmpegAudioSource::~FfmpegAudioSource() {
    if (swr_) swr_free(&swr_);
    if (frame_) av_frame_free(&frame_);
    if (pkt_) av_packet_free(&pkt_);
    if (codec_) avcodec_free_context(&codec_);
    if (fmt_) avformat_close_input(&fmt_);
}

std::unique_ptr<FfmpegAudioSource> FfmpegAudioSource::open(const std::string& file,
                                                           std::uint32_t mix_rate,
                                                           std::size_t mix_channels) {
    if (mix_rate == 0 || mix_channels == 0 || mix_channels > kMaxChannels) return nullptr;
    std::unique_ptr<FfmpegAudioSource> s(new FfmpegAudioSource());
    s->mix_rate_ = mix_rate;
    s->mix_channels_ = mix_channels;

    if (avformat_open_input(&s->fmt_, file.c_str(), nullptr, nullptr) < 0) return nullptr;
    if (avformat_find_stream_info(s->fmt_, nullptr) < 0) return nullptr;

    const AVCodec* dec = nullptr;
    const int idx = av_find_best_stream(s->fmt_, AVMEDIA_TYPE_AUDIO, -1, -1, &dec, 0);
    if (idx < 0 || !dec) return nullptr;
    s->stream_index_ = idx;
    AVStream* st = s->fmt_->streams[idx];

    s->codec_ = avcodec_alloc_context3(dec);
    if (!s->codec_) return nullptr;
    if (avcodec_parameters_to_context(s->codec_, st->codecpar) < 0) return nullptr;
    if (avcodec_open2(s->codec_, dec, nullptr) < 0) return nullptr;

    s->codec_rate_ = s->codec_->sample_rate;
    if (!s->build_resampler()) return nullptr;

    // Straight to samples at the mix rate, never via milliseconds: rounding the
    // duration to a millisecond first loses up to 48 samples of a 48 kHz file,
    // and the reader's default out point is this number. A file of 10007
    // samples declared as 9984 stops 23 samples early, which is the same class
    // of defect C1 exists to remove.
    if (st->duration != AV_NOPTS_VALUE && st->duration > 0) {
        s->length_ = av_rescale_q(st->duration, st->time_base,
                                  AVRational{1, static_cast<int>(mix_rate)});
    } else if (s->fmt_->duration != AV_NOPTS_VALUE && s->fmt_->duration > 0) {
        s->length_ = av_rescale_q(s->fmt_->duration, AVRational{1, AV_TIME_BASE},
                                  AVRational{1, static_cast<int>(mix_rate)});
    }

    s->frame_ = av_frame_alloc();
    s->pkt_ = av_packet_alloc();
    if (!s->frame_ || !s->pkt_) return nullptr;
    for (std::size_t ch = 0; ch < mix_channels; ++ch) s->pending_[ch].reserve(8192);
    return s;
}

bool FfmpegAudioSource::build_resampler() {
    if (swr_) swr_free(&swr_);
    AVChannelLayout out_layout;
    av_channel_layout_default(&out_layout, static_cast<int>(mix_channels_));
    // Varispeed rides on the resampler ratio: declaring the input faster than it
    // is makes the same block of output consume more file. Pitch moves with it,
    // which is what varispeed means.
    const double declared = static_cast<double>(codec_rate_) * speed_;
    const int in_rate = static_cast<int>(declared + 0.5);
    const int ok = swr_alloc_set_opts2(&swr_, &out_layout, AV_SAMPLE_FMT_FLTP,
                                       static_cast<int>(mix_rate_), &codec_->ch_layout,
                                       codec_->sample_fmt, in_rate > 0 ? in_rate : 1,
                                       0, nullptr);
    av_channel_layout_uninit(&out_layout);
    if (ok < 0) return false;
    // Mono spread across the pair at unity, which is what the old path
    // delivers. Left to itself the resampler hands mono to every output channel
    // at -3 dB: measured in the product, the derivation of a mono file came out
    // a constant 0,7071 of the file, and `ffmpeg -ac 2` on the same file
    // reproduces it sample for sample outside our code. Without this, moving a
    // show onto C1 quietly drops the level of every mono cue.
    if (codec_->ch_layout.nb_channels == 1 && mix_channels_ > 1) {
        double matrix[kMaxChannels] = {};
        for (std::size_t ch = 0; ch < mix_channels_ && ch < kMaxChannels; ++ch)
            matrix[ch] = 1.0;
        // stride 1: one input channel, so entry o is its weight in output o.
        if (swr_set_matrix(swr_, matrix, 1) < 0) return false;
    }
    return swr_init(swr_) >= 0;
}

std::int64_t FfmpegAudioSource::length() const {
    if (length_ < 0) return -1;
    if (speed_ <= 0.0) return length_;
    return static_cast<std::int64_t>(static_cast<double>(length_) / speed_);
}

void FfmpegAudioSource::set_rate(double rate) {
    if (rate < 1e-6) rate = 1e-6;
    if (rate == speed_) return;
    speed_ = rate;
    // Whatever the resampler still held was converted at the old ratio.
    drop_pending();
    build_resampler();
}

void FfmpegAudioSource::drop_pending() {
    for (std::size_t ch = 0; ch < mix_channels_; ++ch) pending_[ch].clear();
    pending_count_ = 0;
    pending_read_ = 0;
}

void FfmpegAudioSource::convert(const AVFrame* frame) {
    const int in_count = frame ? frame->nb_samples : 0;
    const int out_max = static_cast<int>(swr_get_out_samples(swr_, in_count));
    if (out_max <= 0) return;

    const std::size_t base = pending_count_;
    for (std::size_t ch = 0; ch < mix_channels_; ++ch)
        pending_[ch].resize(base + static_cast<std::size_t>(out_max), 0.0f);

    std::uint8_t* planes[kMaxChannels];
    for (std::size_t ch = 0; ch < mix_channels_; ++ch)
        planes[ch] = reinterpret_cast<std::uint8_t*>(pending_[ch].data() + base);

    const int got = swr_convert(swr_, planes, out_max,
                                frame ? const_cast<const std::uint8_t**>(frame->extended_data)
                                      : nullptr,
                                in_count);
    if (got < 0) return;
    for (std::size_t ch = 0; ch < mix_channels_; ++ch)
        pending_[ch].resize(base + static_cast<std::size_t>(got));
    pending_count_ = base + static_cast<std::size_t>(got);

    // A container may declare a lead-in the decoder still hands over. Dropping
    // it here is what makes index 0 the first sample anyone hears.
    if (skip_remaining_ > 0) {
        const std::size_t avail = pending_count_ - pending_read_;
        const std::size_t drop = static_cast<std::size_t>(
            std::min<std::int64_t>(skip_remaining_, static_cast<std::int64_t>(avail)));
        pending_read_ += drop;
        skip_remaining_ -= static_cast<std::int64_t>(drop);
    }
}

bool FfmpegAudioSource::decode_more() {
    while (true) {
        const int ret = avcodec_receive_frame(codec_, frame_);
        if (ret == 0) {
            convert(frame_);
            av_frame_unref(frame_);
            if (pending_count_ > pending_read_) return true;
            continue;
        }
        if (ret == AVERROR_EOF) {
            if (drained_) return false;
            drained_ = true;
            convert(nullptr);   // the resampler still holds a tail
            return pending_count_ > pending_read_;
        }
        if (ret != AVERROR(EAGAIN)) return false;

        const int got = av_read_frame(fmt_, pkt_);
        if (got < 0) {
            if (sent_eof_) return false;
            sent_eof_ = true;
            avcodec_send_packet(codec_, nullptr);
            continue;
        }
        if (pkt_->stream_index != stream_index_) {
            av_packet_unref(pkt_);
            continue;
        }
        std::size_t side_size = 0;
        const std::uint8_t* side =
            av_packet_get_side_data(pkt_, AV_PKT_DATA_SKIP_SAMPLES, &side_size);
        if (side && side_size >= 4) skip_remaining_ += AV_RL32(side);
        avcodec_send_packet(codec_, pkt_);
        av_packet_unref(pkt_);
    }
}

std::size_t FfmpegAudioSource::take_pending(std::size_t frames, float* const* out,
                                            std::size_t offset) {
    const std::size_t avail = pending_count_ - pending_read_;
    const std::size_t n = std::min(frames, avail);
    for (std::size_t ch = 0; ch < mix_channels_; ++ch)
        std::copy(pending_[ch].begin() + static_cast<std::ptrdiff_t>(pending_read_),
                  pending_[ch].begin() + static_cast<std::ptrdiff_t>(pending_read_ + n),
                  out[ch] + offset);
    pending_read_ += n;
    if (pending_read_ == pending_count_) drop_pending();
    return n;
}

std::size_t FfmpegAudioSource::read(std::size_t frames, float* const* out) {
    std::size_t filled = 0;
    while (filled < frames) {
        if (pending_count_ > pending_read_) {
            filled += take_pending(frames - filled, out, filled);
            continue;
        }
        if (!decode_more()) break;
    }
    pos_ += static_cast<std::int64_t>(filled);
    return filled;
}

bool FfmpegAudioSource::seek(std::int64_t index) {
    if (index < 0) return false;
    AVStream* st = fmt_->streams[stream_index_];
    // The index is in delivered samples, so the file position it names moves
    // with the speed.
    const std::int64_t file_index = static_cast<std::int64_t>(static_cast<double>(index) * speed_);
    const std::int64_t ts = av_rescale_q(file_index, AVRational{1, static_cast<int>(mix_rate_)},
                                         st->time_base);
    if (av_seek_frame(fmt_, stream_index_, ts, AVSEEK_FLAG_BACKWARD) < 0) return false;
    avcodec_flush_buffers(codec_);
    // The resampler holds samples from before the seek; keeping them would put
    // material from the old position at the head of the new one.
    swr_close(swr_);
    if (swr_init(swr_) < 0) return false;
    drop_pending();
    sent_eof_ = false;
    drained_ = false;
    skip_remaining_ = 0;

    // A container seek is packet-granular, so it lands at or before the target.
    // Decoding forward from there is what makes the position exact.
    if (avcodec_receive_frame(codec_, frame_) != 0) {
        while (true) {
            const int got = av_read_frame(fmt_, pkt_);
            if (got < 0) { pos_ = index; return true; }
            if (pkt_->stream_index != stream_index_) { av_packet_unref(pkt_); continue; }
            const std::int64_t pts = pkt_->pts != AV_NOPTS_VALUE ? pkt_->pts : pkt_->dts;
            avcodec_send_packet(codec_, pkt_);
            av_packet_unref(pkt_);
            if (pts != AV_NOPTS_VALUE) {
                const std::int64_t landed = av_rescale_q(
                    pts, st->time_base, AVRational{1, static_cast<int>(mix_rate_)});
                pos_ = static_cast<std::int64_t>(static_cast<double>(landed) / speed_);
                break;
            }
            break;
        }
    }

    std::int64_t to_drop = index - pos_;
    if (to_drop < 0) to_drop = 0;
    std::vector<float> sink[kMaxChannels];
    float* planes[kMaxChannels];
    while (to_drop > 0) {
        const std::size_t chunk = static_cast<std::size_t>(std::min<std::int64_t>(to_drop, 4096));
        for (std::size_t ch = 0; ch < mix_channels_; ++ch) {
            sink[ch].assign(chunk, 0.0f);
            planes[ch] = sink[ch].data();
        }
        const std::size_t got = read(chunk, planes);
        if (got == 0) break;
        to_drop -= static_cast<std::int64_t>(got);
    }
    pos_ = index;
    return true;
}

}   // namespace spectra::host

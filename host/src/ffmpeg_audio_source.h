// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/audio_source.h>

struct AVFormatContext;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwrContext;

namespace spectra::host {

// The only piece that knows FFmpeg. Everything above it works against
// AudioSource and is tested with a fake, which is why the ring, the region and
// the clock all run offline on a machine with no obs-deps.
//
// It delivers in mix format: mix rate, mix channels, float planar. The
// resampler does rate, channel mapping and downmix, so nothing here writes a
// channel matrix.
class FfmpegAudioSource : public AudioSource {
public:
    ~FfmpegAudioSource() override;

    static std::unique_ptr<FfmpegAudioSource> open(const std::string& file,
                                                   std::uint32_t mix_rate,
                                                   std::size_t mix_channels);

    std::uint32_t rate() const override { return mix_rate_; }
    std::size_t channels() const override { return mix_channels_; }
    // In delivered samples, so it shrinks with varispeed: what the reader has
    // left to hand out is what the rest of the engine counts in.
    std::int64_t length() const override;
    // Varispeed as a real ratio. It stays a double all the way down; the
    // integer percent the old path clamped to has no counterpart here.
    void set_rate(double rate) override;
    bool seek(std::int64_t index) override;
    std::size_t read(std::size_t frames, float* const* out) override;

    std::int64_t position() const { return pos_; }

private:
    FfmpegAudioSource() = default;
    // Decodes one frame into the pending planes. False once nothing more will
    // arrive, the resampler tail included.
    bool decode_more();
    void convert(const AVFrame* frame);
    void drop_pending();
    bool build_resampler();
    std::size_t take_pending(std::size_t frames, float* const* out, std::size_t offset);

    AVFormatContext* fmt_{nullptr};
    AVCodecContext* codec_{nullptr};
    AVFrame* frame_{nullptr};
    AVPacket* pkt_{nullptr};
    SwrContext* swr_{nullptr};
    int stream_index_{-1};

    std::uint32_t mix_rate_{48000};
    std::size_t mix_channels_{2};
    std::int64_t length_{-1};       // at rate 1.0
    double speed_{1.0};
    int codec_rate_{0};
    std::int64_t pos_{0};
    bool sent_eof_{false};
    bool drained_{false};

    std::vector<float> pending_[8];
    std::size_t pending_count_{0};
    std::size_t pending_read_{0};
    // What the container declares as lead-in to throw away, so that index 0 is
    // the first real sample and the peaks agree with what is heard.
    std::int64_t skip_remaining_{0};
};

}   // namespace spectra::host

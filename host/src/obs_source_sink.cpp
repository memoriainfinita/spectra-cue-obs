// SPDX-License-Identifier: GPL-3.0
#include <obs_source_sink.h>

#include <algorithm>

#include <util/platform.h>

#include <spectra_host/audio_clock.h>

namespace spectra::host {

ObsSourceSink::ObsSourceSink(obs_source_t* bus, std::uint32_t rate, std::size_t channels,
                             std::atomic<float>* balance, DerivationTap* tap)
    : bus_(bus), rate_(rate), channels_(channels), balance_(balance), tap_(tap) {
    for (std::size_t ch = 0; ch < channels_; ++ch)
        scratch_[ch].assign(AudioClock::kBlockFrames, 0.0f);
    planes_.resize(channels_);
}

void ObsSourceSink::emit_block(const float* const* data, std::size_t frames,
                               std::uint64_t timestamp_ns) {
    if (!bus_ || frames == 0) return;
    const float bal = balance_ ? balance_->load(std::memory_order_relaxed) : 0.0f;

    for (std::size_t ch = 0; ch < channels_; ++ch) {
        if (scratch_[ch].size() < frames) scratch_[ch].assign(frames, 0.0f);
        std::copy(data[ch], data[ch] + frames, scratch_[ch].data());
        planes_[ch] = scratch_[ch].data();
    }

    // Stereo balance: attenuate the opposite side (ch 0 = L, ch 1 = R).
    if (bal != 0.0f && channels_ >= 2) {
        const float gl = bal > 0.0f ? 1.0f - bal : 1.0f;
        const float gr = bal < 0.0f ? 1.0f + bal : 1.0f;
        for (std::size_t i = 0; i < frames; ++i) {
            scratch_[0][i] *= gl;
            scratch_[1][i] *= gr;
        }
    }

    // Measured before libobs is handed anything, on the same side as the tap.
    std::uint64_t over = 0;
    float peak = 0.0f;
    for (std::size_t ch = 0; ch < channels_; ++ch) {
        for (std::size_t i = 0; i < frames; ++i) {
            const float a = scratch_[ch][i] < 0.0f ? -scratch_[ch][i] : scratch_[ch][i];
            if (a > peak) peak = a;
            if (a > 1.0f) ++over;
        }
    }
    if (over) clipped_.fetch_add(over, std::memory_order_relaxed);
    if (peak > peak_.load(std::memory_order_relaxed))
        peak_.store(peak, std::memory_order_relaxed);

    struct obs_source_audio out = {};
    for (std::size_t ch = 0; ch < channels_; ++ch)
        out.data[ch] = reinterpret_cast<const std::uint8_t*>(planes_[ch]);
    out.frames = static_cast<std::uint32_t>(frames);
    out.format = AUDIO_FORMAT_FLOAT_PLANAR;
    out.samples_per_sec = rate_;
    out.speakers = static_cast<enum speaker_layout>(channels_);
    out.timestamp = timestamp_ns;
    // Tapped on the same side of obs_source_output_audio as the bench tap, so
    // the two paths stay comparable sample for sample.
    //
    // Read here and not in the clock, which has no libobs: this is the same
    // clock libobs times its own mixing window by, so the two are comparable.
    const std::int64_t lead = static_cast<std::int64_t>(timestamp_ns) -
                              static_cast<std::int64_t>(os_gettime_ns());
    const std::uint64_t seen = lead_blocks_.fetch_add(1, std::memory_order_relaxed);
    if (seen == 0) {
        lead_min_.store(lead, std::memory_order_relaxed);
        lead_max_.store(lead, std::memory_order_relaxed);
    } else {
        if (lead < lead_min_.load(std::memory_order_relaxed)) {
            lead_min_.store(lead, std::memory_order_relaxed);
            lead_min_block_.store(seen, std::memory_order_relaxed);
        }
        if (lead > lead_max_.load(std::memory_order_relaxed))
            lead_max_.store(lead, std::memory_order_relaxed);
    }
    lead_last_.store(lead, std::memory_order_relaxed);

    if (tap_) tap_->write(scratch_[0].data(), static_cast<std::uint32_t>(frames));
    obs_source_output_audio(bus_, &out);
}

}   // namespace spectra::host

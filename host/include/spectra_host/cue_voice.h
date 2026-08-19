// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <spectra/curve.h>
#include <spectra_host/audio_reader.h>
#include <spectra_host/envelope.h>

namespace spectra::host {

// One playing cue. Everything it applies moves per sample: the fade ramp, both
// envelopes and the auto fade-out. The old path moved gain once per engine
// tick, which is where the stepping in a short fade came from.
class CueVoice {
public:
    CueVoice(std::unique_ptr<AudioReader> reader, std::uint32_t rate);

    void set_master(float g) { master_ = g; }
    void arm_volume_fade(float from, float to, const spectra::Curve& curve, spectra::Ms duration);
    void set_volume_envelope(std::vector<EnvPoint> pts) { vol_env_ = std::move(pts); }
    void set_pan_envelope(std::vector<EnvPoint> pts) { pan_env_ = std::move(pts); }
    // `anchor` is the sample index where the fade reaches zero. Unset means the
    // reader's out point.
    void set_auto_fade_out(spectra::Ms duration, const spectra::Curve& curve,
                           std::optional<std::int64_t> anchor);

    AudioReader::ReadState render(std::size_t frames, float* const* out);

    AudioReader& reader() { return *reader_; }
    float master() const { return master_; }
    bool fading() const { return fade_active_; }

private:
    std::unique_ptr<AudioReader> reader_;
    std::uint32_t rate_{48000};
    float master_{1.0f};

    // The ramp is counted in samples, not in milliseconds: a ramp advanced once
    // per block cannot move inside the block, which is the defect C1 exists to
    // remove. FadeRamp advances on engine time and stays where it is used.
    bool fade_active_{false};
    double fade_from_{0.0}, fade_to_{1.0};
    spectra::Curve fade_curve_{};
    std::int64_t fade_len_{0};      // samples
    std::int64_t fade_done_{0};     // samples

    std::vector<EnvPoint> vol_env_;
    std::vector<EnvPoint> pan_env_;

    spectra::Ms auto_fade_{0};
    spectra::Curve auto_fade_curve_{};
    std::optional<std::int64_t> auto_fade_anchor_;
};

}   // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <spectra/curve.h>
#include <spectra_host/audio_reader.h>
#include <spectra_host/envelope.h>

namespace spectra::host {

// What the engine asks of a playing voice. It travels through a fixed ring so
// the clock applies it at a block boundary instead of finding gain or a fade
// changing halfway through a block it is already summing.
struct VoiceCommand {
    enum class Kind { master, seek, devamp, pause, resume, fade };
    Kind kind{Kind::master};
    float from{0.0f};
    bool from_current{false};         // fade from the level sounding when it lands
    float to{1.0f};
    std::int64_t value{0};            // seek index, or fade length in samples
    const spectra::Curve* curve{nullptr};   // owned by the caller, outlives the ring
};

// One playing cue. Everything it applies moves per sample: the fade ramp, both
// envelopes and the auto fade-out. Moved once per engine tick, as
// MediaPlayback does it, the gain of a short fade steps.
class CueVoice {
public:
    CueVoice(std::unique_ptr<AudioReader> reader, std::uint32_t rate);

    void set_master(float g) { master_ = g; }
    void arm_volume_fade(float from, float to, const spectra::Curve& curve, spectra::Ms duration);
    void set_volume_envelope(std::vector<EnvPoint> pts) { vol_env_ = std::move(pts); }
    // File time per delivered time: what places the envelopes, which are file time.
    void set_speed(double speed) { speed_ = speed; }
    void set_pan_envelope(std::vector<EnvPoint> pts) { pan_env_ = std::move(pts); }
    // `anchor` is the sample index where the fade reaches zero. Unset means the
    // reader's out point.
    void set_auto_fade_out(spectra::Ms duration, const spectra::Curve& curve,
                           std::optional<std::int64_t> anchor = std::nullopt);

    AudioReader::ReadState render(std::size_t frames, float* const* out);

    // Engine side. False when the ring is full, which the caller treats as a
    // command it must retry rather than one that silently vanished.
    bool post(const VoiceCommand& cmd);
    // Held while the engine repositions and re-primes the reader. The voice
    // renders silence and does not touch the reader until it is cleared, which
    // is what lets a seek do its I/O off the clock thread.
    void suspend();
    void unsuspend() { suspended_.store(false, std::memory_order_release); }
    bool exhausted() const { return exhausted_.load(std::memory_order_acquire); }

    AudioReader& reader() { return *reader_; }
    // Swapped in when the mix format changes. Only legal with the clock
    // stopped, which is the one moment nothing is reading it.
    void replace_reader(std::unique_ptr<AudioReader> r, std::uint32_t rate) {
        reader_ = std::move(r);
        rate_ = rate;
        exhausted_.store(false, std::memory_order_release);
    }
    float master() const { return master_; }
    bool fading() const { return fade_active_; }

private:
    void drain();
    // The fade at `done` samples while one runs, the master otherwise.
    double level_at(std::int64_t done) const;

    static constexpr std::size_t kCommandRing = 32;
    VoiceCommand ring_[kCommandRing];
    std::atomic<std::size_t> cmd_w_{0};
    std::atomic<std::size_t> cmd_r_{0};
    std::atomic<bool> paused_{false};
    std::atomic<bool> suspended_{false};
    std::atomic<bool> rendering_{false};
    std::atomic<bool> exhausted_{false};

    std::unique_ptr<AudioReader> reader_;
    std::uint32_t rate_{48000};
    double speed_{1.0};
    float master_{1.0f};

    // The ramp is counted in samples, not in milliseconds: a ramp advanced once
    // per block cannot move inside the block. FadeRamp advances on engine time
    // and stays where it is used.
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

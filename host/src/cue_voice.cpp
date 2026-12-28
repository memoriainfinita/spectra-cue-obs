// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/cue_voice.h>

#include <algorithm>
#include <thread>

#include <spectra_host/fadeout.h>
#include <spectra_host/sample_index.h>

namespace spectra::host {

namespace {
constexpr std::size_t kMaxChannels = 8;
}   // namespace

CueVoice::CueVoice(std::unique_ptr<AudioReader> reader, std::uint32_t rate)
    : reader_(std::move(reader)), rate_(rate) {}

void CueVoice::arm_volume_fade(float from, float to, const spectra::Curve& curve,
                               spectra::Ms duration) {
    fade_from_ = from;
    fade_to_ = to;
    fade_curve_ = curve;
    fade_len_ = samples_from_ms(duration, rate_);
    fade_done_ = 0;
    fade_active_ = true;
}

void CueVoice::set_auto_fade_out(spectra::Ms duration, const spectra::Curve& curve,
                                 std::optional<std::int64_t> anchor) {
    auto_fade_ = duration;
    auto_fade_curve_ = curve;
    auto_fade_anchor_ = anchor;
}

bool CueVoice::post(const VoiceCommand& cmd) {
    const std::size_t w = cmd_w_.load(std::memory_order_relaxed);
    const std::size_t r = cmd_r_.load(std::memory_order_acquire);
    if (w - r >= kCommandRing) return false;
    ring_[w % kCommandRing] = cmd;
    cmd_w_.store(w + 1, std::memory_order_release);
    return true;
}

void CueVoice::suspend() {
    // Each side raises its own flag and then looks at the other's, all four in
    // one total order: either render() sees the suspension or this sees the
    // block. Release and acquire alone would let both miss.
    suspended_.store(true, std::memory_order_seq_cst);
    // A block already in flight still holds the reader. Waiting for it is
    // bounded by one block, and it is what keeps the engine's seek off a reader
    // the clock is reading.
    while (rendering_.load(std::memory_order_seq_cst)) std::this_thread::yield();
}

double CueVoice::level_at(std::int64_t done) const {
    // A fade's ends are levels, so while it runs it stands in for the master
    // rather than scaling it: a fade in is armed over a master of zero.
    if (!fade_active_) return static_cast<double>(master_);
    const double t = fade_len_ > 0 ? std::min(1.0, static_cast<double>(done) /
                                                       static_cast<double>(fade_len_))
                                   : 1.0;
    return fade_from_ + (fade_to_ - fade_from_) * spectra::curve_value(fade_curve_, t);
}

void CueVoice::drain() {
    const std::size_t w = cmd_w_.load(std::memory_order_acquire);
    std::size_t r = cmd_r_.load(std::memory_order_relaxed);
    for (; r != w; ++r) {
        const VoiceCommand& c = ring_[r % kCommandRing];
        switch (c.kind) {
            case VoiceCommand::Kind::master: master_ = c.to; break;
            case VoiceCommand::Kind::seek: reader_->set_position(c.value); break;
            case VoiceCommand::Kind::devamp: reader_->devamp(); break;
            case VoiceCommand::Kind::pause: paused_.store(true, std::memory_order_release); break;
            case VoiceCommand::Kind::resume: paused_.store(false, std::memory_order_release); break;
            case VoiceCommand::Kind::fade:
                fade_from_ = c.from_current ? level_at(fade_done_) : c.from;
                fade_to_ = c.to;
                fade_curve_ = c.curve ? *c.curve : spectra::Curve{};
                fade_len_ = c.value;
                fade_done_ = 0;
                fade_active_ = true;
                break;
        }
    }
    cmd_r_.store(r, std::memory_order_release);
}

AudioReader::ReadState CueVoice::render(std::size_t frames, float* const* out) {
    // Announced before looking at the suspension, never after: see suspend().
    rendering_.store(true, std::memory_order_seq_cst);
    struct Guard {
        std::atomic<bool>& f;
        ~Guard() { f.store(false, std::memory_order_release); }
    } guard{rendering_};
    // Silence while the engine is repositioning: the reader is not ours to read.
    if (suspended_.load(std::memory_order_seq_cst)) {
        for (std::size_t ch = 0; ch < 2; ++ch)
            if (out[ch]) std::fill(out[ch], out[ch] + frames, 0.0f);
        return AudioReader::ReadState::ok;
    }

    drain();
    if (paused_.load(std::memory_order_acquire)) {
        const std::size_t chans = std::min(reader_->source().channels(), kMaxChannels);
        for (std::size_t ch = 0; ch < chans; ++ch)
            std::fill(out[ch], out[ch] + frames, 0.0f);
        return AudioReader::ReadState::ok;
    }

    const std::int64_t start = reader_->position();
    const int loops_before = reader_->loops_done();
    const AudioReader::ReadState st = reader_->read(frames, out);
    const std::size_t chans = std::min(reader_->source().channels(), kMaxChannels);
    if (chans == 0) return st;

    // A wrap inside the block means sample i did not come from start + i. The
    // region length undoes it, so the envelopes stay anchored to the file.
    const bool wrapped = reader_->loops_done() > loops_before;
    const std::int64_t ls = reader_->loop_start();
    const std::int64_t le = reader_->loop_end();
    const std::int64_t span = le - ls;

    const std::int64_t anchor =
        auto_fade_anchor_ ? *auto_fade_anchor_ : reader_->out_point();
    // Delivered samples, so the fade lasts what it says at any speed.
    const std::int64_t window = samples_from_ms(auto_fade_, rate_);
    // Only the pass that leaves the loop fades: the others come back.
    const int wraps = reader_->loops_done() - loops_before;
    const bool leaving = !reader_->vamping();

    for (std::size_t i = 0; i < frames; ++i) {
        std::int64_t p = start + static_cast<std::int64_t>(i);
        int pass = 0;
        if (wrapped && span > 0)
            for (; pass < wraps && p >= le; ++pass) p -= span;
        const spectra::Ms at = ms_from_samples(p, rate_, speed_);

        double g = level_at(fade_done_ + static_cast<std::int64_t>(i));

        if (!vol_env_.empty()) g *= envelope_gain(vol_env_, at);

        if (window > 0 && leaving && pass == wraps)
            g *= fadeout_gain(anchor - p, window, auto_fade_curve_);

        // The same shape member_channel_gain pans a video cue with.
        double gl = 1.0, gr = 1.0;
        if (!pan_env_.empty()) {
            const double bal = std::clamp(envelope_interp(pan_env_, at), -1.0, 1.0);
            gl = bal > 0 ? 1.0 - bal : 1.0;
            gr = bal < 0 ? 1.0 + bal : 1.0;
        }

        out[0][i] = static_cast<float>(out[0][i] * g * gl);
        if (chans > 1) out[1][i] = static_cast<float>(out[1][i] * g * gr);
        for (std::size_t ch = 2; ch < chans; ++ch)
            out[ch][i] = static_cast<float>(out[ch][i] * g);
    }

    if (fade_active_) {
        fade_done_ += static_cast<std::int64_t>(frames);
        if (fade_len_ <= 0 || fade_done_ >= fade_len_) {
            fade_active_ = false;
            master_ = static_cast<float>(fade_to_);   // the level it leaves behind
        }
    }
    if (st == AudioReader::ReadState::exhausted)
        exhausted_.store(true, std::memory_order_release);
    return st;
}

}   // namespace spectra::host

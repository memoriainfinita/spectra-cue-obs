// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_cue.h>

#include <spectra/curve.h>

#include <algorithm>
#include <filesystem>

namespace spectra::host {

using spectra::Ms;

// Effective duration from a probed base and rate. play_count 0 = infinite loop
// (unknown duration); any other value plays once in this slice (finite N>1 is a
// later audio task, so duration must not claim N x or it would lie about playback).
static std::optional<Ms> effective_duration(std::optional<Ms> base, double rate, int play_count) {
    if (!base || play_count == 0 || rate <= 0.0) return std::nullopt;  // infinite/unknown
    return Ms{static_cast<long long>(static_cast<double>(base->count()) / rate)};
}

namespace {
class AudioCueInstance : public spectra::CueInstance {
public:
    AudioCueInstance(ObsBackend& obs, ChannelPool& pool, AudioParams params,
                     std::optional<Ms> duration, spectra::CueTypeCallbacks cb)
        : obs_(obs), pool_(pool), params_(std::move(params)),
          duration_(duration), cb_(std::move(cb)) {}

    ~AudioCueInstance() override { stop(); }

    bool start() override {
        auto ch = pool_.acquire();
        if (!ch) return false;              // pool exhausted -> cue broken (spec §2)
        channel_ = *ch;
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        s.looping = params_.play_count == 0;
        s.rate = params_.rate;
        s.preserve_pitch = params_.preserve_pitch;
        // An infinite loop has no natural end: do not wire on_ended, or OBS's
        // media_ended signal would fire "trigger after end" every loop (T3).
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        handle_ = obs_.create_media_source("spectra_audio", s, std::move(on_ended));
        if (!handle_) { pool_.release(channel_); channel_ = -1; return false; }
        obs_.set_audio_mixers(handle_, track_mask_from_levels(params_.levels));
        obs_.set_monitoring(handle_, params_.monitoring);
        float master = master_volume_from_levels(params_.levels);
        obs_.set_volume(handle_, master);
        last_volume_ = master;
        obs_.set_output_channel(channel_, handle_);

        // A cue with fade_in ramps from silence to its master volume on the
        // engine's update() ticks (design §1b). The target is the cue-type's
        // master level, which is why fade-in lives here, not in the core.
        if (params_.fade_in && params_.fade_in->duration > Ms{0}) {
            obs_.set_volume(handle_, 0.0f);
            last_volume_ = 0.0;
            arm_fade(0.0, master, params_.fade_in->curve, params_.fade_in->duration);
        }
        return true;
    }

    void stop() override {
        if (channel_ >= 0) {
            obs_.set_output_channel(channel_, SourceHandle{});
            pool_.release(channel_);
            channel_ = -1;
        }
        if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
    }

    void pause() override {
        paused_ = true;
        if (handle_) obs_.pause_backing(handle_);
    }
    void resume() override {
        paused_ = false;
        reseat_ = true;                            // skip the pause gap on next update
        if (handle_) obs_.resume_backing(handle_);
    }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "volume" || !handle_) return;
        arm_fade(current_volume(), value, curve, duration);
    }

    void update(Ms now) override {
        if (paused_) return;
        if (!have_last_ || reseat_) { last_now_ = now; have_last_ = true; reseat_ = false; }
        Ms delta = now - last_now_;
        last_now_ = now;
        if (delta < Ms{0}) delta = Ms{0};

        if (fading_ && handle_) {
            fade_active_ += delta;
            double t = fade_duration_.count() > 0
                           ? std::min(1.0, static_cast<double>(fade_active_.count()) /
                                               fade_duration_.count())
                           : 1.0;
            double v = fade_from_ + (fade_to_ - fade_from_) * spectra::curve_value(fade_curve_, t);
            obs_.set_volume(handle_, static_cast<float>(v));
            last_volume_ = v;
            if (t >= 1.0) fading_ = false;
        }
        if (handle_ && cb_.on_progress) {
            if (auto pos = obs_.media_time(handle_)) {
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(pos->count()) /
                                                      duration_->count())
                                  : 0.0;
                cb_.on_progress(prog, *pos);
            }
        }
    }

    std::optional<Ms> duration() const override { return duration_; }

private:
    double current_volume() const { return last_volume_; }

    // Shared by fade_to (fade_out/panic/fade cues) and the fade_in at start().
    void arm_fade(double from, double to, const spectra::Curve& curve, Ms duration) {
        fading_ = true;
        fade_from_ = from;
        fade_to_ = to;
        fade_curve_ = curve;
        fade_duration_ = duration;
        fade_active_ = Ms{0};
        have_last_ = false;
    }

    ObsBackend& obs_;
    ChannelPool& pool_;
    AudioParams params_;
    std::optional<Ms> duration_;
    spectra::CueTypeCallbacks cb_;
    int channel_{-1};
    SourceHandle handle_{};
    bool paused_{false};
    bool fading_{false};
    bool have_last_{false};
    bool reseat_{false};
    Ms last_now_{0};
    Ms fade_active_{0};
    Ms fade_duration_{0};
    double fade_from_{1.0};
    double fade_to_{0.0};
    double last_volume_{1.0};
    spectra::Curve fade_curve_{};
};
}  // namespace

spectra::PropertyDescriptor AudioCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.default_fade_param = "volume";
    d.properties = {
        {"file", "Audio file", "file", {{"filters", "*.wav *.mp3 *.flac *.ogg *.m4a"}}},
        {"levels", "Level matrix", "matrix", {}},
        {"play_count", "Play count", "number", {{"min", 0}}},
        {"rate", "Rate", "number", {{"min", 0.03}, {"max", 33.0}}},
        {"preserve_pitch", "Preserve pitch", "bool", {}},
        {"monitoring", "Monitoring", "enum",
         {{"values", {"none", "monitor_only", "monitor_and_output"}}}},
    };
    return d;
}

// Pre-GO validation (design §5): the operator sees broken cues before firing.
// A missing file marks the cue broken at load/arm, not only at start.
bool AudioCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::optional<Ms> AudioCueType::duration_of(const spectra::Cue& cue) const {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    return effective_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
}

std::unique_ptr<spectra::CueInstance> AudioCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    auto dur = effective_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
    return std::make_unique<AudioCueInstance>(obs_, pool_, std::move(p), dur, std::move(callbacks));
}

}  // namespace spectra::host

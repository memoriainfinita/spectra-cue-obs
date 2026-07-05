// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_cue.h>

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
        obs_.set_volume(handle_, master_volume_from_levels(params_.levels));
        obs_.set_output_channel(channel_, handle_);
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

    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, Ms) override {}
    std::optional<Ms> duration() const override { return duration_; }

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
    AudioParams params_;
    std::optional<Ms> duration_;
    spectra::CueTypeCallbacks cb_;
    int channel_{-1};
    SourceHandle handle_{};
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

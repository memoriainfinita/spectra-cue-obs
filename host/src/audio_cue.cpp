// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_cue.h>

#include <spectra_host/media_playback.h>

#include <algorithm>
#include <filesystem>

namespace spectra::host {

using spectra::Ms;

namespace {
class AudioCueInstance : public spectra::CueInstance {
public:
    AudioCueInstance(ObsBackend& obs, ChannelPool& pool, AudioParams params,
                     std::optional<Ms> duration, spectra::CueTypeCallbacks cb)
        : mp_(obs, pool), params_(std::move(params)), duration_(duration), cb_(std::move(cb)) {}

    ~AudioCueInstance() override { mp_.stop(); }

    bool start() override {
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        s.looping = params_.play_count == 0;
        s.rate = params_.rate;
        s.preserve_pitch = params_.preserve_pitch;
        // An infinite loop has no natural end: do not wire on_ended, or OBS's
        // media_ended signal would fire "trigger after end" every loop.
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        float master = master_volume_from_levels(params_.levels);
        if (!mp_.create("spectra_audio", s, master, track_mask_from_levels(params_.levels),
                        params_.monitoring, std::move(on_ended)))
            return false;
        mp_.attach_to_channel();
        // fade_in ramps from silence to the cue-type master volume (design 1b).
        if (params_.fade_in && params_.fade_in->duration > Ms{0}) {
            mp_.set_volume(0.0f);
            mp_.arm_volume_fade(0.0f, master, params_.fade_in->curve, params_.fade_in->duration);
        }
        return true;
    }

    void stop() override { mp_.stop(); }
    void pause() override { paused_ = true; mp_.pause(); }
    void resume() override { paused_ = false; mp_.resume(); }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "volume") return;
        mp_.arm_volume_fade(mp_.volume(), static_cast<float>(value), curve, duration);
    }

    void update(Ms now) override {
        mp_.update(now);
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_.media_time()) {
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(pos->count()) /
                                                      static_cast<double>(duration_->count()))
                                  : 0.0;
                cb_.on_progress(prog, *pos);
            }
        }
    }

    std::optional<Ms> duration() const override { return duration_; }

private:
    MediaPlayback mp_;
    AudioParams params_;
    std::optional<Ms> duration_;
    spectra::CueTypeCallbacks cb_;
    bool paused_{false};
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

bool AudioCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::optional<Ms> AudioCueType::duration_of(const spectra::Cue& cue) const {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    return effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
}

std::unique_ptr<spectra::CueInstance> AudioCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    auto dur = effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
    return std::make_unique<AudioCueInstance>(obs_, pool_, std::move(p), dur, std::move(callbacks));
}

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_cue.h>

#include <spectra_host/media_playback.h>

#include <algorithm>
#include <filesystem>
#include <utility>
#include <vector>

namespace spectra::host {

using spectra::Ms;

namespace {
class AudioCueInstance : public spectra::CueInstance {
public:
    AudioCueInstance(ObsBackend& obs, BusManager& buses, AudioParams params,
                     std::optional<Ms> duration, spectra::CueTypeCallbacks cb)
        : mp_(obs), buses_(buses), params_(std::move(params)), duration_(duration),
          cb_(std::move(cb)) {}

    ~AudioCueInstance() override { mp_.stop(); }

    bool start() override {
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        s.looping = params_.play_count == 0;
        s.rate = params_.rate;
        s.preserve_pitch = params_.preserve_pitch;
        s.start_ms = params_.media_in;
        // An infinite loop has no natural end: do not wire on_ended, or OBS's
        // media_ended signal would fire "trigger after end" every loop.
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        if (!mp_.create_for_bus("spectra_audio", s, std::move(on_ended)))
            return false;
        bool fading = params_.fade_in && params_.fade_in->duration > Ms{0};
        // Dedup sends by resolved bus (fallback to main can collide); last wins.
        std::vector<std::pair<SourceHandle, float>> resolved;
        for (const auto& snd : params_.sends) {
            SourceHandle bus = buses_.resolve(snd.bus);
            if (!bus) continue;
            bool replaced = false;
            for (auto& r : resolved) if (r.first == bus) { r.second = snd.level; replaced = true; break; }
            if (!replaced) resolved.push_back({bus, snd.level});
        }
        if (resolved.empty()) return false;   // no bus at all -> cue broken
        for (auto& [bus, trim] : resolved) mp_.attach_send(bus, trim);
        mp_.set_master(fading ? 0.0f : params_.volume);
        mp_.apply_in_point();
        if (fading)
            mp_.arm_volume_fade(0.0f, params_.volume, params_.fade_in->curve,
                                params_.fade_in->duration);
        return true;
    }

    void stop() override { mp_.stop(); }
    void pause() override { paused_ = true; mp_.pause(); }
    void resume() override { paused_ = false; mp_.resume(); }
    void seek(spectra::Ms position) override { mp_.seek(position); }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "volume") return;
        mp_.arm_volume_fade(mp_.volume(), static_cast<float>(value), curve, duration);
    }

    void update(Ms now) override {
        mp_.update(now);
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_.media_time()) {
                Ms played = *pos - params_.media_in;   // media_time is file-time
                if (played < Ms{0}) played = Ms{0};
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(played.count()) /
                                                      static_cast<double>(duration_->count()))
                                  : 0.0;
                cb_.on_progress(prog, played);
            }
        }
    }

    std::optional<Ms> duration() const override { return duration_; }

private:
    MediaPlayback mp_;
    BusManager& buses_;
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
        {"sends", "Sends", "sends", {}},
        {"volume", "Volume", "fader", {}},
        {"loop", "Loop", "bool", {}},
        {"rate", "Speed (1 = normal)", "number", {{"min", 0.1}, {"max", 2.0}}},
        {"media_in_ms", "Media in (ms)", "number", {{"min", 0}}},
    };
    return d;
}

nlohmann::json AudioCueType::default_params() const {
    return {{"loop", false}, {"rate", 1.0},
            {"sends", nlohmann::json::array({{{"bus", spectra::kMainBusId}, {"level", 1.0}}})},
            {"volume", 1.0}};
}

bool AudioCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::optional<Ms> AudioCueType::duration_of(const spectra::Cue& cue) const {
    AudioParams p = audio_params_from_cue(cue);
    return effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.media_in);
}

std::unique_ptr<spectra::CueInstance> AudioCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue);
    auto dur = effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.media_in);
    return std::make_unique<AudioCueInstance>(obs_, buses_, std::move(p), dur, std::move(callbacks));
}

}  // namespace spectra::host

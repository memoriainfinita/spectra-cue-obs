// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_cue.h>

#include <spectra_host/media_playback.h>
#include <spectra_host/sample_index.h>

#include <algorithm>
#include <filesystem>
#include <utility>
#include <vector>

namespace spectra::host {

using spectra::Ms;

namespace {
class AudioCueInstance : public spectra::CueInstance {
public:
    AudioCueInstance(std::unique_ptr<Playback> mp, BusManager& buses, AudioParams params,
                     std::optional<Ms> duration, std::optional<Ms> pass_ms,
                     std::optional<Ms> file_end,
                     spectra::CueTypeCallbacks cb, bool startable)
        : mp_(std::move(mp)), buses_(buses), params_(std::move(params)), duration_(duration),
          pass_ms_(pass_ms), file_end_(file_end), cb_(std::move(cb)), startable_(startable) {}

    ~AudioCueInstance() override { mp_->stop(); }

    bool start() override {
        if (!startable_) return false;   // in-point past the end: broken, no restart storm
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        s.rate = params_.rate;
        s.start_ms = params_.media_in;
        s.loop_start_ms = params_.loop_start;
        s.loop_end_ms = params_.loop_end;
        s.out_ms = params_.media_out;
        s.loop_count = params_.loop_count;
        s.volume_envelope = lane_points(params_.automation, "volume");
        s.pan_envelope = lane_points(params_.automation, "pan");
        s.fade_out_ms = params_.fade_out ? params_.fade_out->duration : Ms{0};
        s.fade_out_curve = params_.fade_out ? params_.fade_out->curve : spectra::Curve{};
        s.natural_end_ms = file_end_;
        // Native gapless loop only when infinite, no in-point, no loop region and
        // no out: any of those needs the host to drive the loop by position.
        s.looping = params_.play_count == 0 && params_.media_in == Ms{0} &&
                    !params_.loop_start && !params_.loop_end && !params_.media_out;
        auto cb = cb_;
        std::function<void()> on_finished = [cb] { if (cb.on_finished) cb.on_finished(); };
        if (!mp_->create_for_bus("spectra_audio", s, std::move(on_finished)))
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
        for (auto& [bus, trim] : resolved) mp_->attach_send(bus, trim);
        mp_->set_master(fading ? 0.0f : params_.volume);
        mp_->apply_in_point();
        if (fading)
            mp_->arm_volume_fade(0.0f, params_.volume, params_.fade_in->curve,
                                params_.fade_in->duration);
        return true;
    }

    void stop() override { mp_->stop(); }
    void pause() override { paused_ = true; mp_->pause(); }
    void resume() override { paused_ = false; mp_->resume(); }
    void seek(spectra::Ms position) override {
        mp_->seek(file_from_play(position, params_.rate));
    }
    void devamp() override { mp_->devamp(); }
    bool vamping() const override { return mp_->vamping(); }
    int loops_done() const override { return mp_->loops_done(); }
    int loops_total() const override { return mp_->loops_total(); }
    std::optional<Ms> media_position() const override {
        auto t = mp_->media_time();
        if (!t) return std::nullopt;
        Ms p = *t - params_.media_in;
        return p < Ms{0} ? Ms{0} : p;
    }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "volume") return;
        mp_->fade_volume_to(static_cast<float>(value), curve, duration);
    }

    void update(Ms now) override {
        mp_->update(now);
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_->media_time()) {
                Ms played = *pos - params_.media_in;   // media_time is file-time
                if (played < Ms{0}) played = Ms{0};
                played = play_from_file(played, params_.rate);   // the duration is playing time
                double prog = 0.0;
                if (duration_ && duration_->count() > 0) {
                    if (params_.play_count == 0) {
                        // Finite loop region: accumulate the closed region passes so
                        // the bar is monotonic despite media_time jumping to loop start.
                        played += play_from_file(mp_->region_consumed(), params_.rate);
                        prog = std::min(1.0, played.count() / static_cast<double>(duration_->count()));
                    } else {
                        // Cumulative across finite whole-cue passes: window = duration_/N.
                        int n = params_.play_count < 1 ? 1 : params_.play_count;
                        double per_pass = static_cast<double>(duration_->count()) / n;
                        double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                        prog = std::min(1.0, (mp_->plays_done() + frac) / n);
                        played += Ms{static_cast<long long>(mp_->plays_done() * per_pass)};
                    }
                } else if (pass_ms_ && pass_ms_->count() > 0) {
                    // Infinite loop: no finite total, but each pass has a window.
                    // Report the fraction within the current pass; it resets each loop.
                    prog = std::min(1.0, played.count() / static_cast<double>(pass_ms_->count()));
                }
                cb_.on_progress(prog, played);
            }
        }
    }

    std::optional<Ms> duration() const override { return duration_; }

private:
    std::unique_ptr<Playback> mp_;
    BusManager& buses_;
    AudioParams params_;
    std::optional<Ms> duration_;
    std::optional<Ms> pass_ms_;   // one-pass window (for per-pass progress on an infinite loop)
    std::optional<Ms> file_end_;  // probed base duration (file-end anchor)
    spectra::CueTypeCallbacks cb_;
    bool paused_{false};
    bool startable_{true};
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
        {"play_count", "Play count", "number", {{"min", 1}, {"show_when", {{"loop", false}}}}},
        {"loop_count", "Loop count", "number", {{"min", 0}, {"show_when", {{"loop", true}}}}},
        {"rate", "Speed (1 = normal; pitch shifts)", "number", {{"min", 0.1}, {"max", 2.0}}},
        {"media_in_ms", "Media in (ms)", "number", {{"min", 0}}},
    };
    return d;
}

nlohmann::json AudioCueType::default_params() const {
    return {{"loop", false}, {"play_count", 1}, {"rate", 1.0},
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
    return finite_loop_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.loop_count,
                                p.media_in, p.media_out, p.loop_start, p.loop_end);
}

std::unique_ptr<spectra::CueInstance> AudioCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue);
    auto base = obs_.probe_duration(p.file);
    auto dur = finite_loop_duration(base, p.rate, p.play_count, p.loop_count, p.media_in,
                                    p.media_out, p.loop_start, p.loop_end);
    auto pass = effective_media_duration(base, p.rate, 1, p.media_in, p.media_out);  // one-pass window
    // With a loop region the steady-state pass is the region itself (the first
    // pass is longer because playback enters at the in-point; after a devamp the
    // window is the tail). Reporting the region is the state a vamping cue spends
    // its life in; per-pass progress is best-effort for an indefinite loop.
    if (p.play_count == 0 && p.loop_start && p.loop_end && *p.loop_end > *p.loop_start)
        pass = play_from_file(*p.loop_end - *p.loop_start, p.rate);
    bool startable = !(p.media_in > Ms{0} && base && p.media_in >= *base);
    auto mp = factory_ ? factory_()
                       : std::unique_ptr<Playback>(std::make_unique<MediaPlayback>(obs_));
    return std::make_unique<AudioCueInstance>(std::move(mp), buses_, std::move(p), dur, pass,
                                              base, std::move(callbacks), startable);
}

}  // namespace spectra::host

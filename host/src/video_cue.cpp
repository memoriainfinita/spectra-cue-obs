// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/video_cue.h>

#include <spectra_host/corner_pin.h>
#include <spectra_host/fade_ramp.h>
#include <spectra_host/geometry_params.h>
#include <spectra_host/media_playback.h>
#include <spectra_host/sample_index.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <utility>
#include <vector>

namespace spectra::host {

using spectra::Ms;

namespace {
class VideoCueInstance : public spectra::CueInstance {
public:
    VideoCueInstance(ObsBackend& obs, ChannelPool& pool, BusManager& buses, AudioParams aparams,
                     GeometryParams geom, std::optional<Ms> duration, std::optional<Ms> pass_ms,
                     std::optional<Ms> file_end, spectra::CueTypeCallbacks cb, bool startable)
        : obs_(obs), mp_(obs, pool), buses_(buses), aparams_(std::move(aparams)), geom_(geom),
          duration_(duration), pass_ms_(pass_ms), file_end_(file_end), cb_(std::move(cb)),
          last_opacity_(geom.opacity), startable_(startable) {}

    ~VideoCueInstance() override { mp_.stop(); }

    bool start() override {
        if (!startable_) return false;   // in-point past the end: broken, no restart storm
        MediaSettings s;
        s.file = aparams_.file;
        s.play_count = aparams_.play_count;
        s.rate = aparams_.rate;
        s.start_ms = aparams_.media_in;
        s.loop_start_ms = aparams_.loop_start;
        s.loop_end_ms = aparams_.loop_end;
        s.out_ms = aparams_.media_out;
        s.loop_count = aparams_.loop_count;
        s.volume_envelope = lane_points(aparams_.automation, "volume");
        s.pan_envelope = lane_points(aparams_.automation, "pan");
        s.fade_out_ms = aparams_.fade_out ? aparams_.fade_out->duration : Ms{0};
        s.fade_out_curve = aparams_.fade_out ? aparams_.fade_out->curve : spectra::Curve{};
        s.natural_end_ms = file_end_;
        // Native gapless loop only when infinite, no in-point, no loop region and
        // no out: any of those needs the host to drive the loop by position.
        s.looping = aparams_.play_count == 0 && aparams_.media_in == Ms{0} &&
                    !aparams_.loop_start && !aparams_.loop_end && !aparams_.media_out;
        auto cb = cb_;
        std::function<void()> on_finished = [cb] { if (cb.on_finished) cb.on_finished(); };
        master_ = aparams_.volume;
        if (!mp_.create("spectra_video", s, std::move(on_finished)))
            return false;
        // Geometry BEFORE the channel (ordering contract): the backend wraps the
        // source in a private scene that must exist when the channel is assigned.
        obs_.set_geometry(mp_.handle(), geom_);
        obs_.set_corner_pin(mp_.handle(), geom_.corners);
        obs_.set_opacity(mp_.handle(), geom_.opacity);
        last_opacity_ = geom_.opacity;
        mp_.attach_to_channel();
        mp_.apply_in_point();
        // Audio through the bus: the direct path is silenced by the attach.
        // Dedup sends by resolved bus (fallback to main can collide); last wins.
        bool fading = aparams_.fade_in && aparams_.fade_in->duration > Ms{0};
        std::vector<std::pair<SourceHandle, float>> resolved;
        for (const auto& snd : aparams_.sends) {
            SourceHandle bus = buses_.resolve(snd.bus);
            if (!bus) continue;
            bool replaced = false;
            for (auto& r : resolved) if (r.first == bus) { r.second = snd.level; replaced = true; break; }
            if (!replaced) resolved.push_back({bus, snd.level});
        }
        if (resolved.empty()) return false;
        for (auto& [bus, trim] : resolved) mp_.attach_send(bus, trim);
        mp_.set_master(fading ? 0.0f : master_);
        // fade_in couples opacity + volume from 0 (design 1b, user decision).
        if (fading) {
            obs_.set_opacity(mp_.handle(), 0.0);
            last_opacity_ = 0.0;
            mp_.arm_volume_fade(0.0f, master_, aparams_.fade_in->curve, aparams_.fade_in->duration);
            opacity_fade_.arm(0.0, geom_.opacity, aparams_.fade_in->curve, aparams_.fade_in->duration);
        }
        return true;
    }

    void stop() override { mp_.stop(); }
    void pause() override { paused_ = true; mp_.pause(); }
    void resume() override { paused_ = false; opacity_fade_.reseat(); mp_.resume(); }
    void seek(spectra::Ms position) override {
        mp_.seek(file_from_play(position, aparams_.rate));
    }
    void set_corner_pin(const std::array<double, 8>& c) override {
        geom_.corners = {{c[0], c[1]}, {c[2], c[3]}, {c[4], c[5]}, {c[6], c[7]}};
        obs_.set_corner_pin(mp_.handle(), geom_.corners);
    }
    void devamp() override { mp_.devamp(); }
    bool vamping() const override { return mp_.vamping(); }
    int loops_done() const override { return mp_.loops_done(); }
    int loops_total() const override { return mp_.loops_total(); }
    std::optional<Ms> media_position() const override {
        auto t = mp_.media_time();
        if (!t) return std::nullopt;
        Ms p = *t - aparams_.media_in;
        return p < Ms{0} ? Ms{0} : p;
    }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param == "volume") {
            mp_.fade_volume_to(static_cast<float>(value), curve, duration);
        } else if (param == "opacity") {
            // Coupled: opacity to `value`, volume to master * value, same ramp.
            opacity_fade_.arm(last_opacity_, value, curve, duration);
            mp_.fade_volume_to(static_cast<float>(master_ * value), curve, duration);
        }
    }

    void update(Ms now) override {
        mp_.update(now);
        if (!paused_) {
            double base_op = last_opacity_;
            if (opacity_fade_.active()) { base_op = opacity_fade_.advance(now); last_opacity_ = base_op; }
            double shown = base_op * mp_.fadeout_factor();
            if (shown != last_shown_opacity_) {
                obs_.set_opacity(mp_.handle(), shown);
                last_shown_opacity_ = shown;
            }
        }
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_.media_time()) {
                Ms played = *pos - aparams_.media_in;  // media_time is file-time
                if (played < Ms{0}) played = Ms{0};
                played = play_from_file(played, aparams_.rate);   // the duration is playing time
                double prog = 0.0;
                if (duration_ && duration_->count() > 0) {
                    if (aparams_.play_count == 0) {
                        played += play_from_file(mp_.region_consumed(), aparams_.rate);
                        prog = std::min(1.0, played.count() / static_cast<double>(duration_->count()));
                    } else {
                        int n = aparams_.play_count < 1 ? 1 : aparams_.play_count;
                        double per_pass = static_cast<double>(duration_->count()) / n;
                        double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                        prog = std::min(1.0, (mp_.plays_done() + frac) / n);
                        played += Ms{static_cast<long long>(mp_.plays_done() * per_pass)};
                    }
                } else if (pass_ms_ && pass_ms_->count() > 0) {
                    // Infinite loop: fraction within the current pass, resets each loop.
                    prog = std::min(1.0, played.count() / static_cast<double>(pass_ms_->count()));
                }
                cb_.on_progress(prog, played);
            }
        }
    }

    std::optional<Ms> duration() const override { return duration_; }

private:
    ObsBackend& obs_;
    MediaPlayback mp_;
    BusManager& buses_;
    AudioParams aparams_;
    GeometryParams geom_;
    std::optional<Ms> duration_;
    std::optional<Ms> pass_ms_;   // one-pass window (for per-pass progress on an infinite loop)
    std::optional<Ms> file_end_;         // probed base duration (file-end anchor)
    double last_shown_opacity_{-1.0};    // last opacity written (sentinel forces first write)
    spectra::CueTypeCallbacks cb_;
    bool paused_{false};
    double last_opacity_{1.0};
    double master_{1.0};
    FadeRamp opacity_fade_;
    bool startable_{true};
};
}  // namespace

spectra::PropertyDescriptor VideoCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.default_fade_param = "opacity";
    d.properties = {
        {"file", "Video file", "file", {{"filters", "*.mp4 *.mkv *.mov *.webm"}}},
        {"sends", "Sends", "sends", {}},
        {"volume", "Volume", "fader", {}},
        {"loop", "Loop", "bool", {}},
        {"play_count", "Play count", "number", {{"min", 1}, {"show_when", {{"loop", false}}}}},
        {"loop_count", "Loop count", "number", {{"min", 0}, {"show_when", {{"loop", true}}}}},
        {"rate", "Speed (1 = normal; pitch shifts)", "number", {{"min", 0.1}, {"max", 2.0}}},
        {"media_in_ms", "Media in (ms)", "number", {{"min", 0}}},
        {"x", "X (px)", "number", {}},
        {"y", "Y (px)", "number", {}},
        {"scale", "Scale (x)", "number", {{"min", 0.0}}},
        {"rotation", "Rotation (deg)", "number", {}},
        {"opacity", "Opacity (0-1)", "number", {{"min", 0.0}, {"max", 1.0}}},
        {"anchor", "Anchor", "enum",
         {{"values", {"top_left", "top_center", "top_right", "center_left", "center",
                      "center_right", "bottom_left", "bottom_center", "bottom_right"}}}},
        {"fill", "Fill mode", "enum", {{"values", {"fit", "fill", "stretch"}}}},
    };
    return d;
}

nlohmann::json VideoCueType::default_params() const {
    return {{"loop", false}, {"play_count", 1}, {"rate", 1.0},
            {"sends", nlohmann::json::array({{{"bus", spectra::kMainBusId}, {"level", 1.0}}})},
            {"volume", 1.0},
            {"x", 0.0}, {"y", 0.0}, {"scale", 1.0}, {"rotation", 0.0},
            {"opacity", 1.0}, {"anchor", "center"}, {"fill", "fit"}};
}

bool VideoCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::optional<Ms> VideoCueType::duration_of(const spectra::Cue& cue) const {
    AudioParams p = audio_params_from_cue(cue);
    return finite_loop_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.loop_count,
                                p.media_in, p.media_out, p.loop_start, p.loop_end);
}

std::unique_ptr<spectra::CueInstance> VideoCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue);
    GeometryParams g = geometry_params_from_cue(cue);
    auto base = obs_.probe_duration(p.file);
    auto dur = finite_loop_duration(base, p.rate, p.play_count, p.loop_count, p.media_in,
                                    p.media_out, p.loop_start, p.loop_end);
    auto pass = effective_media_duration(base, p.rate, 1, p.media_in, p.media_out);  // one-pass window
    // With a loop region the steady-state pass is the region itself (mirrors
    // audio_cue: first pass longer via the in-point, the tail after a devamp).
    if (p.play_count == 0 && p.loop_start && p.loop_end && *p.loop_end > *p.loop_start)
        pass = play_from_file(*p.loop_end - *p.loop_start, p.rate);
    bool startable = !(p.media_in > Ms{0} && base && p.media_in >= *base);
    return std::make_unique<VideoCueInstance>(obs_, pool_, buses_, std::move(p), g, dur, pass,
                                              base, std::move(callbacks), startable);
}

}  // namespace spectra::host

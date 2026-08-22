// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/obs_backend.h>

#include <algorithm>
#include <map>
#include <memory>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// Records operations and lets tests drive media time and the "ended" signal.
class FakeObsBackend : public ObsBackend {
public:
    struct SourceRec {
        std::string name;
        MediaSettings settings;
        std::function<void()> on_ended;
        float volume{1.0f};
        std::uint32_t track_mask{0};
        MonitoringType monitoring{MonitoringType::none};
        Ms time{0};
        std::optional<Ms> pending_seek;      // async seek in flight (seek_latency)
        int seek_countdown{0};               // media_time polls until it lands
        std::vector<std::string> media_ops;  // pause/seek/resume order (in-point)
        bool released{false};
        bool paused{false};
        bool is_image{false};
        bool geometry_set{false};
        GeometryParams geometry{};
        double opacity{1.0};
        bool channel_assigned{false};
        bool corner_pin_set{false};
        CornerPin corner_pin{};
        bool is_bus{false};
        std::function<void(float, bool)> on_level;
        bool muted{false};
        float balance{0.0f};
        float source_balance{0.0f};   // per-source pan (set_source_balance)
        std::map<void*, float> sends;   // bus ptr -> send trim (multi-bus)
        float master{1.0f};             // source master volume
        bool destroyed{false};       // bus: destroy_bus called
    };

    // Real OBS applies seeks on the media thread: media_time keeps returning
    // the old position for a while. >0 = polls before a seek lands; 0 = sync.
    int seek_latency{0};
    std::map<int, SourceHandle> channels;                 // channel -> handle (or null)
    std::vector<std::unique_ptr<SourceRec>> sources;      // stable addresses
    std::map<std::string, Ms> probe_table;                // file -> duration
    bool bad_geometry_order{false};  // set if set_geometry runs after the channel

    SourceRec* rec(SourceHandle h) { return static_cast<SourceRec*>(h.ptr); }

    SourceHandle create_media_source(const std::string& name, const MediaSettings& s,
                                     std::function<void()> on_ended) override {
        auto r = std::make_unique<SourceRec>();
        r->name = name; r->settings = s; r->on_ended = std::move(on_ended);
        SourceHandle h{r.get()};
        sources.push_back(std::move(r));
        return h;
    }
    void release_source(SourceHandle h) override { if (h) rec(h)->released = true; }
    void set_output_channel(int ch, SourceHandle h) override {
        channels[ch] = h;
        if (h) rec(h)->channel_assigned = true;
    }
    void media_restart(SourceHandle h) override { if (h) rec(h)->time = Ms{0}; }
    void seek_media(SourceHandle h, Ms t) override {
        if (!h) return;
        if (seek_latency > 0) {
            rec(h)->pending_seek = t;
            rec(h)->seek_countdown = seek_latency;
        } else {
            rec(h)->time = t;
        }
        rec(h)->media_ops.push_back("seek");
    }
    void set_volume(SourceHandle h, float v) override { if (h) rec(h)->volume = v; }
    void set_audio_mixers(SourceHandle h, std::uint32_t m) override { if (h) rec(h)->track_mask = m; }
    void set_monitoring(SourceHandle h, MonitoringType t) override { if (h) rec(h)->monitoring = t; }
    void pause_backing(SourceHandle h) override {
        if (!h) return;
        rec(h)->paused = true;
        rec(h)->media_ops.push_back("pause");
    }
    void resume_backing(SourceHandle h) override {
        if (!h) return;
        rec(h)->paused = false;
        rec(h)->media_ops.push_back("resume");
    }
    std::optional<Ms> media_time(SourceHandle h) override {
        if (!h) return std::nullopt;
        auto* r = rec(h);
        if (r->pending_seek && --r->seek_countdown <= 0) {
            r->time = *r->pending_seek;
            r->pending_seek.reset();
        }
        return r->time;
    }
    std::optional<Ms> probe_duration(const std::string& f) override {
        auto it = probe_table.find(f);
        return it == probe_table.end() ? std::nullopt : std::optional<Ms>(it->second);
    }
    SourceHandle create_image_source(const std::string& name, const std::string& file) override {
        auto r = std::make_unique<SourceRec>();
        r->name = name; r->settings.file = file; r->is_image = true;
        SourceHandle h{r.get()};
        sources.push_back(std::move(r));
        return h;
    }
    void set_geometry(SourceHandle h, const GeometryParams& g) override {
        if (!h) return;
        if (rec(h)->channel_assigned) bad_geometry_order = true;
        rec(h)->geometry_set = true; rec(h)->geometry = g; rec(h)->opacity = g.opacity;
    }
    void set_opacity(SourceHandle h, double o) override { if (h) rec(h)->opacity = o; }
    void set_corner_pin(SourceHandle h, const CornerPin& c) override {
        if (!h) return;
        rec(h)->corner_pin_set = true;
        rec(h)->corner_pin = c;
    }

    SourceHandle create_bus(const std::string& name,
                            std::function<void(float, bool)> on_level) override {
        auto r = std::make_unique<SourceRec>();
        r->name = name; r->is_bus = true; r->on_level = std::move(on_level);
        r->track_mask = 0x3F;   // native default: all tracks on
        SourceHandle h{r.get()};
        sources.push_back(std::move(r));
        return h;
    }
    void destroy_bus(SourceHandle h) override { if (h) { rec(h)->destroyed = true; rec(h)->released = true; } }
    void attach_to_bus(SourceHandle bus, SourceHandle member) override {
        if (!member) return;
        rec(member)->sends[bus.ptr] = 1.0f;   // default unity until set_send_gain
        rec(member)->track_mask = 0;
        rec(member)->monitoring = MonitoringType::none;
    }
    void detach_from_bus(SourceHandle bus, SourceHandle member) override {
        if (member) rec(member)->sends.erase(bus.ptr);
    }
    void set_send_gain(SourceHandle bus, SourceHandle member, float g) override {
        if (member) rec(member)->sends[bus.ptr] = g;
    }
    void set_source_master(SourceHandle member, float g) override {
        if (member) rec(member)->master = g;
    }
    void set_source_balance(SourceHandle member, float pan) override {
        if (member) rec(member)->source_balance = pan;
    }
    float bus_volume(SourceHandle h) override { return h ? rec(h)->volume : 0.f; }
    void set_bus_volume(SourceHandle h, float v) override {
        if (!h) return;
        rec(h)->volume = v;
        if (rec(h)->on_level) rec(h)->on_level(v, rec(h)->muted);  // native signal fires inline
    }
    bool bus_mute(SourceHandle h) override { return h && rec(h)->muted; }
    void set_bus_mute(SourceHandle h, bool m) override {
        if (!h) return;
        rec(h)->muted = m;
        if (rec(h)->on_level) rec(h)->on_level(rec(h)->volume, m);
    }
    float bus_balance(SourceHandle h) override { return h ? rec(h)->balance : 0.f; }
    void set_bus_balance(SourceHandle h, float b) override { if (h) rec(h)->balance = b; }
    std::uint32_t audio_mixers(SourceHandle h) override { return h ? rec(h)->track_mask : 0; }
    MonitoringType monitoring(SourceHandle h) override {
        return h ? rec(h)->monitoring : MonitoringType::none;
    }
    void set_source_name(SourceHandle h, const std::string& n) override {
        if (h) rec(h)->name = n;
    }

    // --- OBS environment control (obs cue-type) ---
    ObsEnvironment env;                       // canned; tests populate it
    std::vector<nlohmann::json> obs_calls;    // ordered setter log

    ObsEnvironment enumerate_environment() override { return env; }
    void set_program_scene(const std::string& s, const std::string& cue) override {
        obs_calls.push_back({{"op", "set_program_scene"}, {"scene", s}, {"cue", cue}});
    }
    void set_source_visible(const std::string& scene, const std::string& src, bool vis,
                            const std::string& cue) override {
        obs_calls.push_back({{"op", "set_source_visible"}, {"scene", scene},
                             {"source", src}, {"visible", vis}, {"cue", cue}});
    }
    void set_muted(const std::string& src, bool m, const std::string& cue) override {
        obs_calls.push_back({{"op", "set_muted"}, {"source", src}, {"muted", m}, {"cue", cue}});
    }
    void set_filter_enabled(const std::string& src, const std::string& f, bool en,
                            const std::string& cue) override {
        obs_calls.push_back({{"op", "set_filter_enabled"}, {"source", src},
                             {"filter", f}, {"enabled", en}, {"cue", cue}});
    }
    void trigger_transition(const std::string& preview, const std::string& cue) override {
        obs_calls.push_back({{"op", "trigger_transition"}, {"scene", preview}, {"cue", cue}});
    }
    void set_recording(bool a) override {
        obs_calls.push_back({{"op", "set_recording"}, {"active", a}});
    }
    void set_streaming(bool a) override {
        obs_calls.push_back({{"op", "set_streaming"}, {"active", a}});
    }
    void trigger_hotkey(const std::string& name, const std::string& cue) override {
        obs_calls.push_back({{"op", "trigger_hotkey"}, {"hotkey", name}, {"cue", cue}});
    }

    // --- Source lifecycle ---
    // Kept against env, so a test asserts on what a later enumerate shows and
    // not on a recorded call: creating a source and finding it in the scene is
    // the behaviour, the log is not.
    std::vector<std::string> kinds{"ffmpeg_source", "wasapi_output_capture"};
    std::map<std::string, std::string> created_kinds;
    std::map<std::string, std::string> created_settings;
    std::map<std::string, bool> created_visible;
    std::map<std::string, MonitoringType> named_monitoring;

    bool env_has_source(const std::string& name) const {
        for (const auto& entry : env.scene_sources)
            for (const auto& s : entry.second)
                if (s == name) return true;
        return false;
    }
    ObsEdit create_source(const std::string& scene, const std::string& name,
                          const std::string& kind, const std::string& settings_json,
                          bool visible) override {
        if (std::find(env.scenes.begin(), env.scenes.end(), scene) == env.scenes.end())
            return ObsEdit::no_such_scene;
        if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end())
            return ObsEdit::unknown_kind;
        if (env_has_source(name)) return ObsEdit::name_taken;
        env.scene_sources[scene].push_back(name);
        created_kinds[name] = kind;
        created_settings[name] = settings_json;
        created_visible[name] = visible;
        return ObsEdit::ok;
    }
    ObsEdit remove_source(const std::string& name) override {
        for (auto& entry : env.scene_sources) {
            auto it = std::find(entry.second.begin(), entry.second.end(), name);
            if (it != entry.second.end()) { entry.second.erase(it); return ObsEdit::ok; }
        }
        return ObsEdit::no_such_source;
    }
    ObsEdit set_source_settings(const std::string& name,
                                const std::string& settings_json) override {
        if (!env_has_source(name)) return ObsEdit::no_such_source;
        created_settings[name] = settings_json;
        return ObsEdit::ok;
    }
    ObsEdit set_source_monitoring(const std::string& source, MonitoringType t) override {
        if (!env_has_source(source)) return ObsEdit::no_such_source;
        named_monitoring[source] = t;
        return ObsEdit::ok;
    }
    ObsEdit restart_media(const std::string& source) override {
        if (!env_has_source(source)) return ObsEdit::no_such_source;
        obs_calls.push_back({{"op", "restart_media"}, {"source", source}});
        return ObsEdit::ok;
    }
    std::vector<std::string> source_kinds() override { return kinds; }
    std::string last_recording_path;
    std::string last_recording() override { return last_recording_path; }
    // The reporter the real backend calls from the UI thread. Tests that want to
    // see a report call report() by hand: this fake never fails an action.
    std::function<void(const std::string&, const std::string&)> reporter;
    void set_error_reporter(
        std::function<void(const std::string&, const std::string&)> fn) override {
        reporter = std::move(fn);
    }

    // Test helpers.
    void set_time(SourceHandle h, Ms t) { if (h) rec(h)->time = t; }
    void end_media(SourceHandle h) { if (h && rec(h)->on_ended) rec(h)->on_ended(); }
};

}  // namespace spectra::host

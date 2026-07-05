// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/obs_backend.h>

#include <map>
#include <memory>
#include <vector>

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
        bool released{false};
        bool paused{false};
        bool is_image{false};
        bool geometry_set{false};
        GeometryParams geometry{};
        double opacity{1.0};
        bool channel_assigned{false};
    };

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
    void set_volume(SourceHandle h, float v) override { if (h) rec(h)->volume = v; }
    void set_audio_mixers(SourceHandle h, std::uint32_t m) override { if (h) rec(h)->track_mask = m; }
    void set_monitoring(SourceHandle h, MonitoringType t) override { if (h) rec(h)->monitoring = t; }
    void pause_backing(SourceHandle h) override { if (h) rec(h)->paused = true; }
    void resume_backing(SourceHandle h) override { if (h) rec(h)->paused = false; }
    std::optional<Ms> media_time(SourceHandle h) override {
        return h ? std::optional<Ms>(rec(h)->time) : std::nullopt;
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

    // Test helpers.
    void set_time(SourceHandle h, Ms t) { if (h) rec(h)->time = t; }
    void end_media(SourceHandle h) { if (h && rec(h)->on_ended) rec(h)->on_ended(); }
};

}  // namespace spectra::host

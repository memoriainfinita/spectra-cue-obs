// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>

#include <spectra_host/obs_backend.h>

struct obs_scene;
struct obs_scene_item;   // libobs tag; obs_sceneitem_t = struct obs_scene_item
struct obs_source;

namespace spectra::host {

// The only libobs-touching component. Mechanisms validated in the PoC
// (docs/poc-resultados.md): ffmpeg_source on an output channel, volume ramp,
// audio mixers + monitoring, media_ended signal; private-scene geometry +
// color_filter_v2 opacity for the visual cue-types.
class RealObsBackend : public ObsBackend {
public:
    SourceHandle create_media_source(const std::string& name, const MediaSettings&,
                                     std::function<void()> on_ended) override;
    SourceHandle create_image_source(const std::string& name, const std::string& file) override;
    void release_source(SourceHandle) override;
    void set_output_channel(int channel, SourceHandle) override;
    void media_restart(SourceHandle) override;
    void set_volume(SourceHandle, float) override;
    void set_audio_mixers(SourceHandle, std::uint32_t) override;
    void set_monitoring(SourceHandle, MonitoringType) override;
    void pause_backing(SourceHandle) override;
    void resume_backing(SourceHandle) override;
    std::optional<Ms> media_time(SourceHandle) override;
    std::optional<Ms> probe_duration(const std::string& file) override;
    void set_geometry(SourceHandle, const GeometryParams&) override;
    void set_opacity(SourceHandle, double) override;

private:
    // inner source -> its private-scene wrapper (scene owns the item; the filter
    // lives on the inner source's filter list).
    struct Visual { obs_scene* scene{nullptr}; obs_scene_item* item{nullptr}; obs_source* filter{nullptr}; };
    std::map<obs_source*, Visual> visuals_;
    std::map<std::string, std::optional<Ms>> probe_cache_;  // file -> duration; spec: snapshot must not re-probe
};

}  // namespace spectra::host

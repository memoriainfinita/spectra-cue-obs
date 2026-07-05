// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// The only libobs-touching component. Mechanisms validated in the PoC
// (docs/poc-resultados.md): ffmpeg_source on an output channel, volume ramp,
// audio mixers + monitoring, media_ended signal.
class RealObsBackend : public ObsBackend {
public:
    SourceHandle create_media_source(const std::string& name, const MediaSettings&,
                                     std::function<void()> on_ended) override;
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
};

}  // namespace spectra::host

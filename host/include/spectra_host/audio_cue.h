// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue_type.h>
#include <spectra_host/audio_params.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

class AudioCueType : public spectra::CueType {
public:
    AudioCueType(ObsBackend& obs, ChannelPool& pool, MonitoringType default_monitoring)
        : obs_(obs), pool_(pool), default_monitoring_(default_monitoring) {}

    std::string id() const override { return "audio"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;  // target set and file exists
    std::optional<spectra::Ms> duration_of(const spectra::Cue& cue) const override;
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
    MonitoringType default_monitoring_;
};

}  // namespace spectra::host

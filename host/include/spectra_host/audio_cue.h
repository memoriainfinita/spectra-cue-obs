// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue_type.h>
#include <spectra_host/audio_params.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

class AudioCueType : public spectra::CueType {
public:
    AudioCueType(ObsBackend& obs, BusManager& buses) : obs_(obs), buses_(buses) {}

    std::string id() const override { return "audio"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;  // target set and file exists
    std::optional<spectra::Ms> duration_of(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
    BusManager& buses_;
};

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue_type.h>
#include <spectra_host/audio_params.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/obs_backend.h>
#include <spectra_host/playback.h>

#include <functional>
#include <memory>

namespace spectra::host {

class AudioCueType : public spectra::CueType {
public:
    // What builds the thing that plays a cue. The cue never learns which chain
    // it got, so the tap decides once at startup instead of per cue. Unset
    // means the media-source chain, which is what the old path did.
    using PlaybackFactory = std::function<std::unique_ptr<Playback>()>;

    AudioCueType(ObsBackend& obs, BusManager& buses, PlaybackFactory factory = {})
        : obs_(obs), buses_(buses), factory_(std::move(factory)) {}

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
    PlaybackFactory factory_;
};

}  // namespace spectra::host

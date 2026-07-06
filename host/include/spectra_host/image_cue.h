// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

class ImageCueType : public spectra::CueType {
public:
    ImageCueType(ObsBackend& obs, ChannelPool& pool) : obs_(obs), pool_(pool) {}

    std::string id() const override { return "image"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
};

}  // namespace spectra::host

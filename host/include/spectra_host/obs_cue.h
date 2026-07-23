// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Controls OBS objects (scenes, sources, filters, transport). Unlike the
// control cue-type, it is NOT engine-intercepted: it has a real instance whose
// start() runs the action against the backend and finishes at once.
class ObsCueType : public spectra::CueType {
public:
    explicit ObsCueType(ObsBackend& obs) : obs_(obs) {}
    std::string id() const override { return "obs"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    // Instant action cue: 0, not indefinite (the base default is nullopt).
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
};

}  // namespace spectra::host

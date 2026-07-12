// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>

namespace spectra::host {

// Metadata-only type: the engine runs control cues itself (begin_control) and
// validates their target against the show, so create_instance never runs.
// Registering it puts "control" in /api/descriptors, which is what drives the
// Add menu and the inspector.
class ControlCueType : public spectra::CueType {
public:
    std::string id() const override { return "control"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;
};

}  // namespace spectra::host

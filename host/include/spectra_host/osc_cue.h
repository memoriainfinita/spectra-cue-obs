// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/osc_sender.h>

namespace spectra::host {

// Emits an OSC message on trigger. Instant, fire-and-forget (mold: the obs
// cue-type). The message is encoded pure and sent through the OscSender seam.
class OscCueType : public spectra::CueType {
public:
    explicit OscCueType(OscSender& sender) : sender_(sender) {}
    std::string id() const override { return "osc"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    OscSender& sender_;
};

}  // namespace spectra::host

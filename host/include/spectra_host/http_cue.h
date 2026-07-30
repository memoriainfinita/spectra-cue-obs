// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/http_sender.h>

namespace spectra::host {

// Fires an HTTP request on trigger. Instant, fire-and-forget (mold: OscCueType).
// The request is resolved pure and sent through the HttpSender seam.
class HttpCueType : public spectra::CueType {
public:
    explicit HttpCueType(HttpSender& sender) : sender_(sender) {}
    std::string id() const override { return "http"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    HttpSender& sender_;
};

}  // namespace spectra::host

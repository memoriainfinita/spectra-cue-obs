// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// Emits MIDI messages on trigger. Instant, fire-and-forget (mold: OscCueType).
// Messages are encoded pure and sent through the MidiSender seam.
class MidiCueType : public spectra::CueType {
public:
    explicit MidiCueType(MidiSender& sender) : sender_(sender) {}
    std::string id() const override { return "midi"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    MidiSender& sender_;
};

}  // namespace spectra::host

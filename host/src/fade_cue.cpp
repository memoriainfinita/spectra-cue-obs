// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/fade_cue.h>

namespace spectra::host {

spectra::PropertyDescriptor FadeCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"target_cue", "Target cue", "cue", {}},
        {"param", "Parameter (blank = target default)", "string", {}},
        {"to", "Fade to", "fader", {}},
        {"curve", "Curve", "enum",
         {{"values", {"linear", "ease_in", "ease_out", "s_curve"}}}},
        {"stop_target", "Stop target at end", "bool", {}},
    };
    return d;
}

nlohmann::json FadeCueType::default_params() const {
    // Fade-to-silence-and-stop is the common case for a fresh fade cue.
    return {{"to", 0.0}, {"curve", "linear"}, {"stop_target", true}};
}

bool FadeCueType::validate(const spectra::Cue& cue) const {
    // The engine checks fade targets against the show itself (validate_all);
    // reject only the obviously empty target here.
    return !cue.target.empty();
}

std::unique_ptr<spectra::CueInstance> FadeCueType::create_instance(
    const spectra::Cue&, spectra::CueTypeCallbacks) {
    // Never reached: the engine intercepts type "fade" before instance creation.
    return nullptr;
}

}  // namespace spectra::host

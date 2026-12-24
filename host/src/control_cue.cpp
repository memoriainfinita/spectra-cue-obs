// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/control_cue.h>

namespace spectra::host {

spectra::PropertyDescriptor ControlCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    // show_when: the inspector renders the property only while the named
    // param has that value (fade settings are noise for start/stop/...).
    d.properties = {
        {"target_cue", "Target cue", "cue", {}},
        {"action", "Action", "enum",
         {{"values", {"fade", "start", "stop", "pause", "resume", "devamp"}}}},
        // kind "duration" edits the cue's duration override (the fade/ramp
        // time); it is the same value as Duration in Basics, surfaced here.
        {"fade_time", "Fade time", "duration",
         {{"show_when", {{"action", {"fade", "start"}}}}}},
        // Blank lets the target's type pick (volume for audio, opacity for visuals).
        {"param", "Param to fade", "enum",
         {{"values", {"", "volume", "opacity"}}, {"show_when", {{"action", "fade"}}}}},
        {"to", "Fade to", "fader", {{"show_when", {{"action", "fade"}}}}},
        // Curve also shapes the fade-in that a start with a duration forces.
        {"curve", "Curve", "enum",
         {{"values", {"linear", "ease_in", "ease_out", "s_curve"}},
          {"show_when", {{"action", {"fade", "start"}}}}}},
        {"stop_target", "Stop target at end", "bool",
         {{"show_when", {{"action", "fade"}}}}},
    };
    return d;
}

nlohmann::json ControlCueType::default_params() const {
    // Fade-to-silence-and-stop is the common case for a fresh control cue.
    return {{"action", "fade"}, {"to", 0.0}, {"curve", "linear"},
            {"stop_target", true}};
}

bool ControlCueType::validate(const spectra::Cue& cue) const {
    // The engine checks control targets against the show itself (validate_all);
    // reject only the obviously empty target here.
    return !cue.target.empty();
}

std::unique_ptr<spectra::CueInstance> ControlCueType::create_instance(
    const spectra::Cue&, spectra::CueTypeCallbacks) {
    // Never reached: the engine intercepts type "control" before instance creation.
    return nullptr;
}

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>

namespace spectra::host {

// What an obs action says when the thing it names is not there.
//
// The failures happen on the OBS UI thread, long after the cue instance is
// gone, so until now they only reached the OBS log: the cue did nothing and the
// panel said nothing. These compose the message that travels back through
// Engine::report_error -> cue_error -> toast + Log, and they live here, header
// only, so the wording is under test without libobs.
//
// The quotes matter: a scene named "Cam 2 " is indistinguishable from "Cam 2"
// otherwise, and a trailing space is exactly the kind of typo that gets you here.

inline std::string obs_scene_missing(const std::string& scene) {
    return "OBS scene not found: \"" + scene + "\"";
}

inline std::string obs_source_missing(const std::string& source) {
    return "OBS source not found: \"" + source + "\"";
}

inline std::string obs_filter_missing(const std::string& source, const std::string& filter) {
    return "OBS filter not found: \"" + filter + "\" on \"" + source + "\"";
}

inline std::string obs_hotkey_missing(const std::string& hotkey) {
    return "OBS hotkey not found: \"" + hotkey + "\"";
}

inline std::string obs_needs_studio_mode() {
    return "OBS transition needs Studio Mode, which is off";
}

}  // namespace spectra::host

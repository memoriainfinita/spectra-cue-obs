// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/obs_capability.h>

namespace spectra::host {

namespace {
// Typed reads: a plugin passing 3 where a name goes must hear about it, not
// have it silently become "" and mute the wrong source.
bool str_arg(const nlohmann::json& a, const char* key, std::string& out) {
    if (!a.contains(key) || !a[key].is_string()) return false;
    out = a[key].get<std::string>();
    return true;
}
bool bool_arg(const nlohmann::json& a, const char* key, bool& out) {
    if (!a.contains(key) || !a[key].is_boolean()) return false;
    out = a[key].get<bool>();
    return true;
}
// A plugin is not a cue: a failure of one of these actions is reported with no
// cue id, so it reaches the toast and the Log without marking a row.
const std::string kNoCue;

nlohmann::json environment_json(const ObsEnvironment& e) {
    nlohmann::json scene_sources = nlohmann::json::object();
    for (const auto& entry : e.scene_sources) scene_sources[entry.first] = entry.second;
    nlohmann::json filters = nlohmann::json::object();
    for (const auto& entry : e.source_filters) filters[entry.first] = entry.second;
    nlohmann::json hotkeys = nlohmann::json::array();
    for (const auto& h : e.hotkeys)
        hotkeys.push_back({{"name", h.name}, {"description", h.description}});
    return {{"scenes", e.scenes},
            {"scene_sources", scene_sources},
            {"audio_sources", e.audio_sources},
            {"source_filters", filters},
            {"hotkeys", hotkeys}};
}
}  // namespace

CapabilityResult ObsCapability::call(const CapabilityCall& c) {
    const auto& a = c.args;
    std::string s1, s2;
    bool b1 = false;

    if (c.method == "enumerate")
        return CapabilityResult::good(environment_json(obs_.enumerate_environment()));
    if (c.method == "set_scene") {
        if (!str_arg(a, "scene", s1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.set_program_scene(s1, kNoCue);
        return CapabilityResult::good();
    }
    if (c.method == "set_source_visible") {
        std::string scene;
        if (!str_arg(a, "scene", scene) || !str_arg(a, "source", s1) ||
            !bool_arg(a, "visible", b1))
            return CapabilityResult::bad(kErrBadArgs);
        obs_.set_source_visible(scene, s1, b1, kNoCue);
        return CapabilityResult::good();
    }
    if (c.method == "set_muted") {
        if (!str_arg(a, "source", s1) || !bool_arg(a, "muted", b1))
            return CapabilityResult::bad(kErrBadArgs);
        obs_.set_muted(s1, b1, kNoCue);
        return CapabilityResult::good();
    }
    if (c.method == "set_filter_enabled") {
        if (!str_arg(a, "source", s1) || !str_arg(a, "filter", s2) ||
            !bool_arg(a, "enabled", b1))
            return CapabilityResult::bad(kErrBadArgs);
        obs_.set_filter_enabled(s1, s2, b1, kNoCue);
        return CapabilityResult::good();
    }
    if (c.method == "trigger_transition") {
        if (!str_arg(a, "scene", s1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.trigger_transition(s1, kNoCue);
        return CapabilityResult::good();
    }
    if (c.method == "set_recording") {
        if (!bool_arg(a, "active", b1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.set_recording(b1);
        return CapabilityResult::good();
    }
    if (c.method == "set_streaming") {
        if (!bool_arg(a, "active", b1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.set_streaming(b1);
        return CapabilityResult::good();
    }
    if (c.method == "trigger_hotkey") {
        if (!str_arg(a, "hotkey", s1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.trigger_hotkey(s1, kNoCue);
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

}  // namespace spectra::host

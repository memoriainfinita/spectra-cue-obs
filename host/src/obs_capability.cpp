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

// The lifecycle verbs answer their caller instead of reporting, so each outcome
// needs a word of the fixed vocabulary.
CapabilityResult from_edit(ObsEdit e) {
    switch (e) {
        case ObsEdit::ok: return CapabilityResult::good();
        case ObsEdit::name_taken: return CapabilityResult::bad(kErrBusy);
        case ObsEdit::unknown_kind: return CapabilityResult::bad(kErrBadArgs);
        default: return CapabilityResult::bad(kErrNotFound);   // scene or source
    }
}
// settings crosses the seam as JSON text (obs_backend.h). A string or an array
// where the object goes is refused, not stringified: obs_data_create_from_json
// would take "\"x\"" and build a source with no settings at all.
bool settings_arg(const nlohmann::json& a, std::string& out) {
    if (!a.contains("settings") || !a["settings"].is_object()) return false;
    out = a["settings"].dump();
    return true;
}
bool monitoring_arg(const nlohmann::json& a, MonitoringType& out) {
    std::string word;
    if (!str_arg(a, "monitoring", word)) return false;
    if (word == "none") out = MonitoringType::none;
    else if (word == "monitor_only") out = MonitoringType::monitor_only;
    else if (word == "monitor_and_output") out = MonitoringType::monitor_and_output;
    else return false;
    return true;
}

nlohmann::json environment_json(const ObsEnvironment& e) {
    nlohmann::json scene_sources = nlohmann::json::object();
    for (const auto& entry : e.scene_sources) scene_sources[entry.first] = entry.second;
    nlohmann::json filters = nlohmann::json::object();
    for (const auto& entry : e.source_filters) filters[entry.first] = entry.second;
    nlohmann::json hotkeys = nlohmann::json::array();
    for (const auto& h : e.hotkeys)
        hotkeys.push_back({{"name", h.name}, {"description", h.description}});
    return {{"scenes", e.scenes},
            {"program_scene", e.program_scene},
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
    if (c.method == "create_source") {
        std::string scene, settings;
        bool visible = true;
        if (!str_arg(a, "scene", scene) || !str_arg(a, "name", s1) ||
            !str_arg(a, "kind", s2) || !settings_arg(a, settings))
            return CapabilityResult::bad(kErrBadArgs);
        if (a.contains("visible") && !bool_arg(a, "visible", visible))
            return CapabilityResult::bad(kErrBadArgs);
        return from_edit(obs_.create_source(scene, s1, s2, settings, visible));
    }
    if (c.method == "remove_source") {
        if (!str_arg(a, "name", s1)) return CapabilityResult::bad(kErrBadArgs);
        return from_edit(obs_.remove_source(s1));
    }
    if (c.method == "set_source_settings") {
        std::string settings;
        if (!str_arg(a, "name", s1) || !settings_arg(a, settings))
            return CapabilityResult::bad(kErrBadArgs);
        return from_edit(obs_.set_source_settings(s1, settings));
    }
    if (c.method == "set_source_monitoring") {
        MonitoringType type{};
        if (!str_arg(a, "source", s1) || !monitoring_arg(a, type))
            return CapabilityResult::bad(kErrBadArgs);
        return from_edit(obs_.set_source_monitoring(s1, type));
    }
    if (c.method == "restart_media") {
        if (!str_arg(a, "source", s1)) return CapabilityResult::bad(kErrBadArgs);
        return from_edit(obs_.restart_media(s1));
    }
    if (c.method == "source_kinds")
        return CapabilityResult::good({{"kinds", obs_.source_kinds()}});
    if (c.method == "last_recording")
        return CapabilityResult::good({{"path", obs_.last_recording()}});
    return CapabilityResult::bad(kErrUnknownMethod);
}

}  // namespace spectra::host

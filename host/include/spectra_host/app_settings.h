// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra/clock.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

struct AppSettings {
    int pool_lo{32};
    int pool_hi{63};
    Ms panic_fade{500};
    Ms autosave_interval{60000};
    MonitoringType default_monitoring{MonitoringType::none};
    int network_port{4470};
    int osc_input_port{9000};
    // Ids of the plugins the user has switched on. What is installed and
    // enabled belongs to this machine, not to the show. Per-plugin data lives
    // in each plugin's own folder, so nothing unknown is stored here.
    std::vector<std::string> enabled_plugins;
};

AppSettings app_settings_from_json(const nlohmann::json&);
nlohmann::json app_settings_to_json(const AppSettings&);

// The settings the panel edits, merged from `patch` (settings.json keys):
// panic_fade_ms, autosave_interval_ms, default_monitoring. The ports have their
// own commands because they only take effect at the next start. All or nothing: returns an empty string when applied, else the reason, and leaves
// `s` untouched. A patch naming none of them is refused too.
std::string apply_settings_patch(AppSettings& s, const nlohmann::json& patch);
// Those three plus the configured ports, as the panel reads them back.
nlohmann::json editable_settings_json(const AppSettings&);

// Serialize settings to `path` (pretty JSON). Returns false if the file cannot
// be opened for writing.
bool write_app_settings(const std::filesystem::path& path, const AppSettings&);

}  // namespace spectra::host

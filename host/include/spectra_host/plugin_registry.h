// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra_host/plugin_manifest.h>

namespace spectra::host {

// One folder under the plugins root. A plugin that cannot load is still a
// DiscoveredPlugin: it is listed with its reason so it never vanishes silently.
struct DiscoveredPlugin {
    std::string id;                  // folder name: the identity, always present
    std::filesystem::path dir;
    PluginManifest manifest;         // only meaningful when loadable
    bool loadable{false};
    std::string error;               // why not, when !loadable
    bool enabled{false};
};

// Scans `root` for `<id>/manifest.json`. `enabled` is the id list from
// AppSettings; `app_version` is compared against each manifest's min_spectra.
// A missing root is an empty list, not a failure. Sorted by id.
//
// Reports folders, not settings: an enabled id with no folder is simply absent
// from the result and is never pruned from settings here, or a temporarily
// unavailable folder would silently forget the user's choice.
std::vector<DiscoveredPlugin> scan_plugins(const std::filesystem::path& root,
                                           const std::vector<std::string>& enabled,
                                           const std::string& app_version);

nlohmann::json plugins_json(const std::vector<DiscoveredPlugin>& plugins);

}  // namespace spectra::host

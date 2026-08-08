// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// Plugin contract version this build implements. A manifest asking for a
// different one is refused with a reason rather than loaded hopefully.
constexpr int kPluginApiVersion = 1;

struct PluginManifest {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string description;
    std::string entrypoint;
    int api{0};
    std::string min_spectra;   // empty = no floor declared
    // Host capabilities the plugin uses. Optional, and NOT a permission: the
    // dispatch never consults it, so declaring nothing and calling udp still
    // works. It turns "this build of spectra does not have what I need" into a
    // line on the plugins screen at install time instead of an
    // unknown_capability in the middle of a show -- the same job api and
    // min_spectra already do. Validated against the registry by the scan, which
    // is the only place that knows the names; a plugin still cannot ask.
    std::vector<std::string> capabilities;
};

struct ManifestResult {
    bool ok{false};
    std::string error;   // names the offending field; surfaced in the plugins screen
    PluginManifest manifest;
};

// The id becomes a URL segment and a folder name: lowercase letters, digits and
// dashes only, so it cannot carry a path separator or a parent reference.
bool plugin_id_valid(const std::string& id);

// The entrypoint becomes a URL path under /plugins/<id>/ and a path under the
// plugin folder. A browser normalises "a/../../b" before sending it, so the
// confinement guard on the server would never see the escape: it has to be
// refused here. Forward slashes allowed, backslashes and ".." segments not.
bool entrypoint_valid(const std::string& entrypoint);

// Dotted numeric compare. An empty `want` means no floor and always passes.
bool version_at_least(const std::string& have, const std::string& want);

ManifestResult parse_plugin_manifest(const nlohmann::json& j);

}  // namespace spectra::host

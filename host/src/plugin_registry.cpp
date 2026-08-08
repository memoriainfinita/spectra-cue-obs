// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/plugin_registry.h>

#include <algorithm>
#include <fstream>

namespace spectra::host {

namespace {
DiscoveredPlugin inspect(const std::filesystem::path& dir, const std::string& app_version,
                         const std::vector<std::string>& known_capabilities) {
    DiscoveredPlugin p;
    p.id = dir.filename().string();
    p.dir = dir;

    std::ifstream in(dir / "manifest.json");
    if (!in) { p.error = "manifest.json is missing or unreadable"; return p; }

    nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded()) { p.error = "manifest.json is not valid JSON"; return p; }

    ManifestResult r = parse_plugin_manifest(j);
    if (!r.ok) { p.error = r.error; return p; }

    if (r.manifest.id != p.id) {
        p.error = "manifest id \"" + r.manifest.id + "\" does not match its folder \"" +
                  p.id + "\"";
        return p;
    }
    if (!version_at_least(app_version, r.manifest.min_spectra)) {
        p.error = "needs spectra " + r.manifest.min_spectra + ", this build is " + app_version;
        return p;
    }
    if (!known_capabilities.empty()) {
        for (const std::string& want : r.manifest.capabilities) {
            if (std::find(known_capabilities.begin(), known_capabilities.end(), want) !=
                known_capabilities.end())
                continue;
            p.error = "needs a capability this build does not have: " + want;
            return p;
        }
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(dir / r.manifest.entrypoint, ec) || ec) {
        p.error = "entrypoint not found: " + r.manifest.entrypoint;
        return p;
    }

    p.manifest = r.manifest;
    p.loadable = true;
    return p;
}
}  // namespace

std::vector<DiscoveredPlugin> scan_plugins(const std::filesystem::path& root,
                                           const std::vector<std::string>& enabled,
                                           const std::string& app_version,
                                           const std::vector<std::string>& known_capabilities) {
    std::vector<DiscoveredPlugin> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec) || ec) return out;

    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        if (ec) break;
        if (!entry.is_directory()) continue;
        out.push_back(inspect(entry.path(), app_version, known_capabilities));
    }

    for (auto& p : out)
        p.enabled = std::find(enabled.begin(), enabled.end(), p.id) != enabled.end();

    std::sort(out.begin(), out.end(),
              [](const DiscoveredPlugin& a, const DiscoveredPlugin& b) { return a.id < b.id; });
    return out;
}

nlohmann::json plugins_json(const std::vector<DiscoveredPlugin>& plugins) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& p : plugins) {
        arr.push_back(nlohmann::json{
            {"id", p.id},
            {"name", p.loadable ? p.manifest.name : p.id},
            {"version", p.manifest.version},
            {"author", p.manifest.author},
            {"description", p.manifest.description},
            {"entrypoint", p.manifest.entrypoint},
            {"capabilities", p.manifest.capabilities},
            {"loadable", p.loadable},
            {"error", p.error},
            {"enabled", p.enabled},
        });
    }
    return arr;
}

}  // namespace spectra::host

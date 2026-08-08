// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/plugin_manifest.h>

#include <sstream>
#include <vector>

namespace spectra::host {

namespace {
std::vector<int> parts_of(const std::string& v) {
    std::vector<int> out;
    std::stringstream ss(v);
    std::string part;
    while (std::getline(ss, part, '.')) {
        try { out.push_back(std::stoi(part)); } catch (...) { out.push_back(0); }
    }
    return out;
}

// Required string field, non-empty. Returns false and fills `error` otherwise.
bool take_string(const nlohmann::json& j, const char* key, std::string& out,
                 std::string& error) {
    if (!j.contains(key) || !j[key].is_string() || j[key].get<std::string>().empty()) {
        error = std::string("missing or empty field: ") + key;
        return false;
    }
    out = j[key].get<std::string>();
    return true;
}
}  // namespace

bool plugin_id_valid(const std::string& id) {
    if (id.empty()) return false;
    for (unsigned char c : id) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!ok) return false;
    }
    return true;
}

bool entrypoint_valid(const std::string& entrypoint) {
    if (entrypoint.empty()) return false;
    if (entrypoint.front() == '/') return false;
    if (entrypoint.find('\\') != std::string::npos) return false;
    if (entrypoint.find(':') != std::string::npos) return false;   // drive letters
    std::size_t start = 0;
    while (start <= entrypoint.size()) {
        std::size_t slash = entrypoint.find('/', start);
        std::string seg = entrypoint.substr(
            start, slash == std::string::npos ? std::string::npos : slash - start);
        if (seg.empty() || seg == "..") return false;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return true;
}

bool version_at_least(const std::string& have, const std::string& want) {
    if (want.empty()) return true;
    auto h = parts_of(have), w = parts_of(want);
    for (std::size_t i = 0; i < h.size() || i < w.size(); ++i) {
        int hv = i < h.size() ? h[i] : 0;
        int wv = i < w.size() ? w[i] : 0;
        if (hv != wv) return hv > wv;
    }
    return true;
}

ManifestResult parse_plugin_manifest(const nlohmann::json& j) {
    ManifestResult r;
    if (!j.is_object()) { r.error = "manifest is not an object"; return r; }

    PluginManifest m;
    if (!take_string(j, "id", m.id, r.error)) return r;
    if (!plugin_id_valid(m.id)) {
        r.error = "invalid id: lowercase letters, digits and dashes only";
        return r;
    }
    if (!take_string(j, "name", m.name, r.error)) return r;
    if (!take_string(j, "version", m.version, r.error)) return r;
    if (!take_string(j, "entrypoint", m.entrypoint, r.error)) return r;
    if (!entrypoint_valid(m.entrypoint)) {
        r.error = "invalid entrypoint: relative path inside the plugin folder, "
                  "forward slashes only";
        return r;
    }

    if (!j.contains("api") || !j["api"].is_number_integer()) {
        r.error = "missing or non-integer field: api";
        return r;
    }
    m.api = j["api"].get<int>();
    if (m.api != kPluginApiVersion) {
        r.error = "unsupported api version " + std::to_string(m.api) +
                  " (this build implements " + std::to_string(kPluginApiVersion) + ")";
        return r;
    }

    m.author = j.value("author", std::string());
    m.description = j.value("description", std::string());
    m.min_spectra = j.value("min_spectra", std::string());

    if (j.contains("capabilities")) {
        if (!j["capabilities"].is_array()) {
            r.error = "field capabilities must be an array of strings";
            return r;
        }
        for (const auto& c : j["capabilities"]) {
            if (!c.is_string() || c.get<std::string>().empty()) {
                r.error = "field capabilities must be an array of strings";
                return r;
            }
            m.capabilities.push_back(c.get<std::string>());
        }
    }

    r.manifest = m;
    r.ok = true;
    return r;
}

}  // namespace spectra::host

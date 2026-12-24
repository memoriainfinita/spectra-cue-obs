// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/app_settings.h>

#include <fstream>

namespace spectra::host {

static const char* mon_name(MonitoringType t) {
    switch (t) {
    case MonitoringType::monitor_only: return "monitor_only";
    case MonitoringType::monitor_and_output: return "monitor_and_output";
    case MonitoringType::none: default: return "none";
    }
}
static MonitoringType mon_parse(const std::string& s) {
    if (s == "monitor_only") return MonitoringType::monitor_only;
    if (s == "monitor_and_output") return MonitoringType::monitor_and_output;
    return MonitoringType::none;
}

AppSettings app_settings_from_json(const nlohmann::json& j) {
    AppSettings s;
    s.pool_lo = j.value("pool_lo", s.pool_lo);
    s.pool_hi = j.value("pool_hi", s.pool_hi);
    s.panic_fade = Ms{j.value("panic_fade_ms", static_cast<long long>(s.panic_fade.count()))};
    s.autosave_interval = Ms{j.value("autosave_interval_ms",
                                     static_cast<long long>(s.autosave_interval.count()))};
    s.default_monitoring = mon_parse(j.value("default_monitoring", std::string("none")));
    s.network_port = j.value("network_port", s.network_port);
    s.osc_input_port = j.value("osc_input_port", s.osc_input_port);
    if (j.contains("enabled_plugins") && j["enabled_plugins"].is_array()) {
        for (const auto& e : j["enabled_plugins"])
            if (e.is_string()) s.enabled_plugins.push_back(e.get<std::string>());
    }
    return s;
}

nlohmann::json app_settings_to_json(const AppSettings& s) {
    return nlohmann::json{
        {"pool_lo", s.pool_lo},
        {"pool_hi", s.pool_hi},
        {"panic_fade_ms", static_cast<long long>(s.panic_fade.count())},
        {"autosave_interval_ms", static_cast<long long>(s.autosave_interval.count())},
        {"default_monitoring", mon_name(s.default_monitoring)},
        {"network_port", s.network_port},
        {"osc_input_port", s.osc_input_port},
        {"enabled_plugins", s.enabled_plugins},
    };
}

std::string apply_settings_patch(AppSettings& s, const nlohmann::json& patch) {
    AppSettings next = s;
    bool any = false;
    std::string bad;
    auto integer = [&](const char* key, long long lo, long long hi, auto&& set) {
        auto it = patch.find(key);
        if (it == patch.end()) return;
        any = true;
        if (!it->is_number_integer() || it->get<long long>() < lo || it->get<long long>() > hi) {
            if (bad.empty()) bad = std::string("invalid ") + key;
            return;
        }
        set(it->get<long long>());
    };
    if (!patch.is_object()) return "nothing to change";
    integer("panic_fade_ms", 0, 60000, [&](long long v) { next.panic_fade = Ms{v}; });
    integer("autosave_interval_ms", 5000, 3600000,
            [&](long long v) { next.autosave_interval = Ms{v}; });
    if (auto it = patch.find("default_monitoring"); it != patch.end()) {
        any = true;
        const std::string v = it->is_string() ? it->get<std::string>() : std::string();
        next.default_monitoring = mon_parse(v);
        if (v != mon_name(next.default_monitoring) && bad.empty())
            bad = "invalid default_monitoring";
    }
    if (!bad.empty()) return bad;
    if (!any) return "nothing to change";
    s = std::move(next);
    return {};
}

nlohmann::json editable_settings_json(const AppSettings& s) {
    return {{"panic_fade_ms", static_cast<long long>(s.panic_fade.count())},
            {"autosave_interval_ms", static_cast<long long>(s.autosave_interval.count())},
            {"default_monitoring", mon_name(s.default_monitoring)},
            {"network_port", s.network_port},
            {"osc_input_port", s.osc_input_port}};
}

bool write_app_settings(const std::filesystem::path& path, const AppSettings& s) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;
    out << app_settings_to_json(s).dump(2);
    return static_cast<bool>(out);
}

}  // namespace spectra::host

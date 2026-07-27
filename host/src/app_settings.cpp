// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/app_settings.h>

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
    };
}

}  // namespace spectra::host

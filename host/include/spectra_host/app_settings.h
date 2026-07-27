// SPDX-License-Identifier: GPL-3.0
#pragma once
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
};

AppSettings app_settings_from_json(const nlohmann::json&);
nlohmann::json app_settings_to_json(const AppSettings&);

}  // namespace spectra::host

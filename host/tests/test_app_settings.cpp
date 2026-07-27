// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/app_settings.h>

using namespace spectra::host;

TEST_CASE("app settings default when keys are missing and round-trip") {
    AppSettings d = app_settings_from_json(nlohmann::json::object());
    REQUIRE(d.pool_lo == 32);
    REQUIRE(d.pool_hi == 63);
    REQUIRE(d.panic_fade == std::chrono::milliseconds{500});
    REQUIRE(d.autosave_interval == std::chrono::milliseconds{60000});
    REQUIRE(d.default_monitoring == MonitoringType::none);
    REQUIRE(d.network_port == 4470);

    AppSettings s{40, 60, std::chrono::milliseconds{250},
                  std::chrono::milliseconds{30000}, MonitoringType::monitor_and_output, 4488};
    AppSettings r = app_settings_from_json(app_settings_to_json(s));
    REQUIRE(r.pool_lo == 40);
    REQUIRE(r.pool_hi == 60);
    REQUIRE(r.panic_fade == std::chrono::milliseconds{250});
    REQUIRE(r.default_monitoring == MonitoringType::monitor_and_output);
    REQUIRE(r.network_port == 4488);
}

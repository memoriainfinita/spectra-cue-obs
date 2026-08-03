// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/app_settings.h>

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace spectra::host;

TEST_CASE("app settings default when keys are missing and round-trip") {
    AppSettings d = app_settings_from_json(nlohmann::json::object());
    REQUIRE(d.pool_lo == 32);
    REQUIRE(d.pool_hi == 63);
    REQUIRE(d.panic_fade == std::chrono::milliseconds{500});
    REQUIRE(d.autosave_interval == std::chrono::milliseconds{60000});
    REQUIRE(d.default_monitoring == MonitoringType::none);
    REQUIRE(d.network_port == 4470);
    REQUIRE(d.osc_input_port == 9000);

    AppSettings s{40, 60, std::chrono::milliseconds{250},
                  std::chrono::milliseconds{30000}, MonitoringType::monitor_and_output, 4488};
    AppSettings r = app_settings_from_json(app_settings_to_json(s));
    REQUIRE(r.pool_lo == 40);
    REQUIRE(r.pool_hi == 60);
    REQUIRE(r.panic_fade == std::chrono::milliseconds{250});
    REQUIRE(r.default_monitoring == MonitoringType::monitor_and_output);
    REQUIRE(r.network_port == 4488);
}

TEST_CASE("enabled_plugins defaults empty and round-trips in order") {
    AppSettings d = app_settings_from_json(nlohmann::json::object());
    REQUIRE(d.enabled_plugins.empty());

    AppSettings s;
    s.enabled_plugins = {"artnet-out", "shot-log"};
    AppSettings r = app_settings_from_json(app_settings_to_json(s));
    REQUIRE(r.enabled_plugins.size() == 2);
    REQUIRE(r.enabled_plugins[0] == "artnet-out");
    REQUIRE(r.enabled_plugins[1] == "shot-log");
}

TEST_CASE("a malformed enabled_plugins value degrades to empty, not a throw") {
    nlohmann::json j = nlohmann::json::object();
    j["enabled_plugins"] = "not-an-array";
    AppSettings r = app_settings_from_json(j);
    REQUIRE(r.enabled_plugins.empty());
}

TEST_CASE("write_app_settings persists a readable settings file") {
    auto path = std::filesystem::temp_directory_path() / "spectra_settings_test.json";
    std::filesystem::remove(path);

    AppSettings s;
    s.network_port = 4501;
    REQUIRE(write_app_settings(path, s));
    REQUIRE(std::filesystem::exists(path));

    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    in.close();
    AppSettings back = app_settings_from_json(nlohmann::json::parse(ss.str()));
    REQUIRE(back.network_port == 4501);

    std::error_code ec;
    std::filesystem::remove(path, ec);
}

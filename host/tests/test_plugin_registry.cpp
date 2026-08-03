// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/plugin_registry.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;
namespace fs = std::filesystem;

namespace {
// Builds a temp plugins root; each call gets a fresh directory.
fs::path fresh_root() {
    static int n = 0;
    auto root = fs::temp_directory_path() / ("spectra_plugins_test_" + std::to_string(++n));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    return root;
}

void write_plugin(const fs::path& root, const std::string& dir_name,
                  const std::string& manifest_body, bool with_entrypoint = true) {
    auto dir = root / dir_name;
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream m(dir / "manifest.json");
    m << manifest_body;
    m.close();
    if (with_entrypoint) { std::ofstream e(dir / "main.mjs"); e << "export function activate(){}"; }
}

std::string manifest_of(const std::string& id, const std::string& min_spectra = "0.1.0") {
    return "{\"id\":\"" + id + "\",\"name\":\"" + id + "\",\"version\":\"1.0.0\","
           "\"entrypoint\":\"main.mjs\",\"api\":1,\"min_spectra\":\"" + min_spectra + "\"}";
}
}  // namespace

TEST_CASE("a missing plugins root scans to an empty list, not an error") {
    auto out = scan_plugins(fs::temp_directory_path() / "spectra_no_such_dir", {}, "0.1.0");
    REQUIRE(out.empty());
}

TEST_CASE("well-formed plugins are discovered and sorted by id") {
    auto root = fresh_root();
    write_plugin(root, "zeta", manifest_of("zeta"));
    write_plugin(root, "alpha", manifest_of("alpha"));

    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE(out.size() == 2);
    REQUIRE(out[0].manifest.id == "alpha");
    REQUIRE(out[1].manifest.id == "zeta");
    REQUIRE(out[0].loadable);
    REQUIRE(out[0].error.empty());
    REQUIRE_FALSE(out[0].enabled);
}

TEST_CASE("the enabled list is crossed in, broken plugins included") {
    auto root = fresh_root();
    write_plugin(root, "alpha", manifest_of("alpha"));
    write_plugin(root, "broken", "{ not json");

    auto out = scan_plugins(root, {"alpha", "broken"}, "0.1.0");
    REQUIRE(out.size() == 2);
    REQUIRE(out[0].manifest.id == "alpha");
    REQUIRE(out[0].enabled);
    REQUIRE(out[1].enabled);
    REQUIRE_FALSE(out[1].loadable);
}

TEST_CASE("a plugin that fails is listed with its reason, never dropped") {
    auto root = fresh_root();
    write_plugin(root, "unreadable", "{ not json");
    write_plugin(root, "noentry", manifest_of("noentry"), /*with_entrypoint=*/false);
    write_plugin(root, "mismatch", manifest_of("other-id"));
    write_plugin(root, "toonew", manifest_of("toonew", "9.9.9"));

    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE(out.size() == 4);
    for (const auto& p : out) {
        REQUIRE_FALSE(p.loadable);
        REQUIRE_FALSE(p.error.empty());
    }
}

TEST_CASE("the manifest id must match the folder name") {
    auto root = fresh_root();
    write_plugin(root, "mismatch", manifest_of("other-id"));
    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE(out.size() == 1);
    REQUIRE_FALSE(out[0].loadable);
    REQUIRE(out[0].error.find("folder") != std::string::npos);
    // The folder name wins as the identity, so the entry is still addressable.
    REQUIRE(out[0].id == "mismatch");
}

TEST_CASE("a plugin below the app version floor is refused with a reason") {
    auto root = fresh_root();
    write_plugin(root, "toonew", manifest_of("toonew", "9.9.9"));
    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE_FALSE(out[0].loadable);
    REQUIRE(out[0].error.find("9.9.9") != std::string::npos);
}

TEST_CASE("an enabled id whose folder is gone is not listed, and stays in settings") {
    auto root = fresh_root();
    write_plugin(root, "alpha", manifest_of("alpha"));

    auto out = scan_plugins(root, {"alpha", "uninstalled"}, "0.1.0");
    // The scan reports folders, not settings: a plugin that is not there is not
    // a broken plugin, it is absent. Pruning the id from settings here would
    // silently forget the user's choice if a folder is temporarily unavailable,
    // so removal is never the scan's job.
    REQUIRE(out.size() == 1);
    REQUIRE(out[0].id == "alpha");
}

TEST_CASE("plugins_json carries what the plugins screen needs, failures included") {
    auto root = fresh_root();
    write_plugin(root, "alpha", manifest_of("alpha"));
    write_plugin(root, "broken", "{ not json");

    auto j = plugins_json(scan_plugins(root, {"alpha"}, "0.1.0"));
    REQUIRE(j.is_array());
    REQUIRE(j.size() == 2);
    REQUIRE(j[0]["id"] == "alpha");
    REQUIRE(j[0]["enabled"] == true);
    REQUIRE(j[0]["loadable"] == true);
    REQUIRE(j[0]["entrypoint"] == "main.mjs");
    REQUIRE(j[1]["id"] == "broken");
    REQUIRE(j[1]["loadable"] == false);
    REQUIRE(j[1]["error"].get<std::string>().empty() == false);
}

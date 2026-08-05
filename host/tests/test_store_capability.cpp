// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/store_capability.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;

namespace {
std::filesystem::path temp_root(const char* name) {
    auto p = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p / "probe-plugin");
    return p;
}
CapabilityCall store_call(const std::string& method) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "store";
    c.method = method;
    return c;
}
}  // namespace

TEST_CASE("store round-trips a plugin's data and starts empty") {
    auto root = temp_root("spectra-store-a");
    StoreCapability cap(root);

    CapabilityResult empty = cap.call(store_call("get"));
    REQUIRE(empty.ok);
    REQUIRE(empty.result.is_object());
    REQUIRE(empty.result.empty());

    auto set = store_call("set");
    set.args = {{"data", {{"seen", 3}, {"label", "x"}}}};
    REQUIRE(cap.call(set).ok);

    CapabilityResult back = cap.call(store_call("get"));
    REQUIRE(back.result["seen"] == 3);
    REQUIRE(back.result["label"] == "x");
    REQUIRE(std::filesystem::exists(root / "probe-plugin" / "data.json"));
}

TEST_CASE("store refuses a set with no object and an unknown method") {
    auto root = temp_root("spectra-store-b");
    StoreCapability cap(root);

    auto bad = store_call("set");
    bad.args = {{"data", 7}};
    REQUIRE(cap.call(bad).error == std::string(kErrBadArgs));

    REQUIRE(cap.call(store_call("wipe")).error == std::string(kErrUnknownMethod));
}

TEST_CASE("store never writes outside the plugin's own folder") {
    auto root = temp_root("spectra-store-c");
    StoreCapability cap(root);

    auto escape = store_call("set");
    escape.plugin = "../..";          // dispatch would refuse it; the capability does too
    escape.args = {{"data", nlohmann::json::object()}};
    REQUIRE_FALSE(cap.call(escape).ok);
    REQUIRE_FALSE(std::filesystem::exists(root.parent_path() / "data.json"));
}

TEST_CASE("store survives a corrupt data.json instead of failing the plugin") {
    auto root = temp_root("spectra-store-d");
    {
        std::ofstream f(root / "probe-plugin" / "data.json");
        f << "{not json";
    }
    StoreCapability cap(root);

    CapabilityResult r = cap.call(store_call("get"));
    REQUIRE(r.ok);
    REQUIRE(r.result.empty());   // an unreadable store reads as empty, and set overwrites it
}

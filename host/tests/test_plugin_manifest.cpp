// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/plugin_manifest.h>

using namespace spectra::host;

static nlohmann::json good_manifest() {
    return nlohmann::json{
        {"id", "artnet-out"}, {"name", "Art-Net output"}, {"version", "1.0.0"},
        {"author", "someone"}, {"description", "sends Art-Net"},
        {"entrypoint", "main.mjs"}, {"api", 1}, {"min_spectra", "0.1.0"}};
}

TEST_CASE("a complete manifest parses") {
    ManifestResult r = parse_plugin_manifest(good_manifest());
    REQUIRE(r.ok);
    REQUIRE(r.manifest.id == "artnet-out");
    REQUIRE(r.manifest.entrypoint == "main.mjs");
    REQUIRE(r.manifest.api == 1);
}

TEST_CASE("missing required fields are rejected by name") {
    for (const char* key : {"id", "name", "version", "entrypoint", "api"}) {
        nlohmann::json j = good_manifest();
        j.erase(key);
        ManifestResult r = parse_plugin_manifest(j);
        REQUIRE_FALSE(r.ok);
        REQUIRE(r.error.find(key) != std::string::npos);
    }
}

TEST_CASE("optional fields default to empty") {
    nlohmann::json j = good_manifest();
    j.erase("author");
    j.erase("description");
    j.erase("min_spectra");
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE(r.ok);
    REQUIRE(r.manifest.author.empty());
    REQUIRE(r.manifest.min_spectra.empty());
}

TEST_CASE("an unsupported api version is refused, not attempted") {
    nlohmann::json j = good_manifest();
    j["api"] = kPluginApiVersion + 1;
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error.find("api") != std::string::npos);
}

TEST_CASE("plugin ids that could escape their folder are invalid") {
    REQUIRE(plugin_id_valid("artnet-out"));
    REQUIRE(plugin_id_valid("a1"));
    REQUIRE_FALSE(plugin_id_valid(""));
    REQUIRE_FALSE(plugin_id_valid(".."));
    REQUIRE_FALSE(plugin_id_valid("a/b"));
    REQUIRE_FALSE(plugin_id_valid("a\\b"));
    REQUIRE_FALSE(plugin_id_valid("a.b"));
    REQUIRE_FALSE(plugin_id_valid("Caps"));
    REQUIRE_FALSE(plugin_id_valid("with space"));
}

TEST_CASE("an invalid id fails the manifest") {
    nlohmann::json j = good_manifest();
    j["id"] = "../evil";
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error.find("id") != std::string::npos);
}

TEST_CASE("version_at_least compares numerically, not as text") {
    REQUIRE(version_at_least("0.1.0", "0.1.0"));
    REQUIRE(version_at_least("0.2.0", "0.1.9"));
    REQUIRE(version_at_least("0.10.0", "0.9.0"));   // text compare would fail here
    REQUIRE(version_at_least("1.0.0", "0.9.9"));
    REQUIRE_FALSE(version_at_least("0.1.0", "0.2.0"));
    REQUIRE(version_at_least("0.1.0", ""));         // no floor declared
}

TEST_CASE("entrypoints that could leave the plugin folder are invalid") {
    REQUIRE(entrypoint_valid("main.mjs"));
    REQUIRE(entrypoint_valid("src/main.mjs"));       // subfolders are fine
    REQUIRE_FALSE(entrypoint_valid(""));
    REQUIRE_FALSE(entrypoint_valid("../main.mjs"));
    REQUIRE_FALSE(entrypoint_valid("src/../../main.mjs"));
    REQUIRE_FALSE(entrypoint_valid("/etc/passwd"));
    REQUIRE_FALSE(entrypoint_valid("C:\\x\\main.mjs"));
    REQUIRE_FALSE(entrypoint_valid("src\\main.mjs"));   // no backslashes: it is a URL too
    REQUIRE_FALSE(entrypoint_valid(".."));
}

TEST_CASE("an escaping entrypoint fails the manifest") {
    nlohmann::json j = good_manifest();
    j["entrypoint"] = "../../settings.json";
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error.find("entrypoint") != std::string::npos);
}

TEST_CASE("manifest: capabilities is optional and must be strings", "[manifest][caps]") {
    nlohmann::json base = {{"id", "p"}, {"name", "P"}, {"version", "1.0.0"},
                           {"entrypoint", "main.mjs"}, {"api", 1}};

    SECTION("absent is fine") {
        ManifestResult r = parse_plugin_manifest(base);
        REQUIRE(r.ok);
        REQUIRE(r.manifest.capabilities.empty());
    }
    SECTION("an array of strings is carried through") {
        base["capabilities"] = {"udp", "store"};
        ManifestResult r = parse_plugin_manifest(base);
        REQUIRE(r.ok);
        REQUIRE(r.manifest.capabilities == std::vector<std::string>{"udp", "store"});
    }
    SECTION("a bare string is refused, naming the field") {
        base["capabilities"] = "udp";
        ManifestResult r = parse_plugin_manifest(base);
        REQUIRE_FALSE(r.ok);
        REQUIRE(r.error.find("capabilities") != std::string::npos);
    }
    SECTION("a non-string element is refused") {
        base["capabilities"] = {"udp", 3};
        REQUIRE_FALSE(parse_plugin_manifest(base).ok);
    }
    SECTION("an empty name is refused") {
        base["capabilities"] = {""};
        REQUIRE_FALSE(parse_plugin_manifest(base).ok);
    }
}

// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/bridge_routes.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;

static HttpRequest req(std::string method, std::string path,
                       std::map<std::string, std::string> headers = {},
                       std::map<std::string, std::string> query = {}) {
    HttpRequest r;
    r.method = std::move(method); r.path = std::move(path);
    r.headers = std::move(headers); r.query = std::move(query);
    r.headers.emplace("host", "127.0.0.1:1");
    return r;
}

TEST_CASE("routes and enforces the token") {
    const std::string tok = "T";
    REQUIRE(route_request(req("GET", "/"), tok) == Route::ui_static);
    REQUIRE(route_request(req("GET", "/app.js"), tok) == Route::ui_static);
    REQUIRE(route_request(req("POST", "/api/cmd", {{"x-spectra-token", "T"}}), tok) == Route::api_cmd);
    REQUIRE(route_request(req("POST", "/api/cmd", {{"x-spectra-token", "BAD"}}), tok) == Route::forbidden);
    REQUIRE(route_request(req("POST", "/api/cmd"), tok) == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/snapshot", {{"x-spectra-token", "T"}}), tok) == Route::api_snapshot);
    REQUIRE(route_request(req("GET", "/api/events", {}, {{"token", "T"}}), tok) == Route::api_events);
    REQUIRE(route_request(req("GET", "/api/events", {}, {{"token", "no"}}), tok) == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/nope", {{"x-spectra-token", "T"}}), tok) == Route::not_found);
}

TEST_CASE("rejects a non-local Host header (DNS rebinding)") {
    HttpRequest r = req("GET", "/");
    r.headers["host"] = "evil.example:80";
    REQUIRE(route_request(r, "T") == Route::forbidden);
}

TEST_CASE("host_ok accepts loopback and enumerated LAN ips") {
    const std::vector<std::string> lan{"192.168.1.50"};
    HttpRequest r = req("GET", "/");           // helper sets host 127.0.0.1:1
    REQUIRE(route_request(r, "T", lan) == Route::ui_static);

    r.headers["host"] = "localhost:4470";
    REQUIRE(route_request(r, "T", lan) == Route::ui_static);

    r.headers["host"] = "192.168.1.50:4470";
    REQUIRE(route_request(r, "T", lan) == Route::ui_static);

    r.headers["host"] = "192.168.1.99:4470";   // not enumerated
    REQUIRE(route_request(r, "T", lan) == Route::forbidden);

    r.headers["host"] = "evil.example:4470";   // arbitrary hostname
    REQUIRE(route_request(r, "T", lan) == Route::forbidden);
}

TEST_CASE("static resolution confines to the ui root") {
    auto root = std::filesystem::temp_directory_path() / "spectra_ui_root";
    std::filesystem::create_directories(root / "vendor");
    { std::ofstream(root / "index.html") << "<html>"; }
    { std::ofstream(root / "vendor" / "preact.mjs") << "x"; }

    // Compare filenames, not full paths: weakly_canonical may expand the temp
    // dir differently (8.3 names) than the raw concatenation.
    REQUIRE(resolve_static(root, "/").value().filename() == "index.html");
    REQUIRE(resolve_static(root, "/vendor/preact.mjs").value().filename() == "preact.mjs");
    REQUIRE_FALSE(resolve_static(root, "/../secret.txt").has_value());
    REQUIRE_FALSE(resolve_static(root, "/vendor/../../secret.txt").has_value());
    REQUIRE_FALSE(resolve_static(root, "/missing.js").has_value());

    // Sibling dir whose name extends the root's must not pass the prefix check.
    auto sibling = std::filesystem::temp_directory_path() / "spectra_ui_root2";
    std::filesystem::create_directories(sibling);
    { std::ofstream(sibling / "leak.txt") << "x"; }
    REQUIRE_FALSE(resolve_static(root, "/../spectra_ui_root2/leak.txt").has_value());
    std::filesystem::remove_all(sibling);
    std::filesystem::remove_all(root);
}

TEST_CASE("GET /api/plugins needs the token") {
    const std::string tok = "T";
    REQUIRE(route_request(req("GET", "/api/plugins"), tok) == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/plugins", {{"x-spectra-token", "T"}}), tok)
            == Route::api_plugins);
}

TEST_CASE("GET /api/peaks needs the token") {
    const std::string tok = "T";
    REQUIRE(route_request(req("GET", "/api/peaks"), tok) == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/peaks", {{"x-spectra-token", "T"}}), tok)
            == Route::api_peaks);
    // Not a GET: no route rather than a route that ignores the method.
    REQUIRE(route_request(req("POST", "/api/peaks", {{"x-spectra-token", "T"}}), tok)
            == Route::not_found);
}

TEST_CASE("plugin assets route like static files, before the ui fallback") {
    // No token: the asset is same-origin, like every other static file.
    REQUIRE(route_request(req("GET", "/plugins/artnet-out/main.mjs"), "T")
            == Route::plugin_asset);
    // The generic GET fallback must not swallow it.
    REQUIRE(route_request(req("GET", "/app.js"), "T") == Route::ui_static);
}

TEST_CASE("resolve_plugin_asset confines to the plugins root") {
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() / "spectra_plugin_assets";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "artnet-out", ec);
    { std::ofstream(root / "artnet-out" / "main.mjs") << "export function activate(){}"; }
    // Sibling root: must not be reachable through the plugins root.
    fs::create_directories(fs::path(root.string() + "2"), ec);
    { std::ofstream(fs::path(root.string() + "2") / "secret.mjs") << "x"; }

    REQUIRE(resolve_plugin_asset(root, "/plugins/artnet-out/main.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/artnet-out/../../secret.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/../spectra_plugin_assets2/secret.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/artnet-out/nope.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/Bad-Id/main.mjs").has_value());

    fs::remove_all(root, ec);
    fs::remove_all(fs::path(root.string() + "2"), ec);
}

TEST_CASE("mime types cover the ui file set") {
    REQUIRE(mime_for("index.html") == "text/html; charset=utf-8");
    REQUIRE(mime_for("app.js") == "text/javascript");
    REQUIRE(mime_for("vendor/preact.mjs") == "text/javascript");
    REQUIRE(mime_for("styles.css") == "text/css");
    REQUIRE(mime_for("strings.json") == "application/json");
}

TEST_CASE("inject_token replaces the placeholder") {
    REQUIRE(inject_token("t=\"__SPECTRA_TOKEN__\";", "abc") == "t=\"abc\";");
}

TEST_CASE("inject_locale keeps only the characters of a language tag") {
    REQUIRE(inject_locale("l=\"__SPECTRA_LOCALE__\";", "es-ES") == "l=\"es-ES\";");
    REQUIRE(inject_locale("l=\"__SPECTRA_LOCALE__\";", "a\";</x>b") == "l=\"axb\";");
}

TEST_CASE("command_needs_loopback flags host-dialog commands") {
    REQUIRE(command_needs_loopback("pick_file"));
    REQUIRE(command_needs_loopback("import_media"));
    REQUIRE(command_needs_loopback("open_show"));
    REQUIRE(command_needs_loopback("save_show"));
    REQUIRE(command_needs_loopback("set_network_port"));
    REQUIRE(command_needs_loopback("set_osc_input_port"));
    REQUIRE(command_needs_loopback("set_app_settings"));
    REQUIRE_FALSE(command_needs_loopback("go"));
    REQUIRE_FALSE(command_needs_loopback("edit_cue"));
    REQUIRE_FALSE(command_needs_loopback("play_cue"));
}

TEST_CASE("open_show asks the caller rather than opening a dialog it was not asked for") {
    // An absent from_autosave is a question, not a no. The caller sent a path
    // and expects no interaction; a modal here answers nobody until someone
    // walks up to the machine and clicks.
    REQUIRE(open_show_needs_autosave_answer({{"cmd", "open_show"}, {"path", "x"}}, true));
    // Answered either way, there is nothing left to ask.
    REQUIRE_FALSE(open_show_needs_autosave_answer({{"from_autosave", true}}, true));
    REQUIRE_FALSE(open_show_needs_autosave_answer({{"from_autosave", false}}, true));
    // No newer autosave: no question exists in the first place.
    REQUIRE_FALSE(open_show_needs_autosave_answer({{"cmd", "open_show"}}, false));
    REQUIRE_FALSE(open_show_needs_autosave_answer({{"from_autosave", true}}, false));
}

TEST_CASE("plugin lifecycle commands are loopback-only") {
    REQUIRE(command_needs_loopback("enable_plugin"));
    REQUIRE(command_needs_loopback("disable_plugin"));
    REQUIRE(command_needs_loopback("reload_plugin"));
    // plugin_call is gated per capability, not by name.
    REQUIRE_FALSE(command_needs_loopback("plugin_call"));
}

TEST_CASE("capabilities that touch the machine are loopback-only, network ones are not") {
    REQUIRE(plugin_capability_needs_loopback("fs"));
    REQUIRE(plugin_capability_needs_loopback("process"));
    REQUIRE(plugin_capability_needs_loopback("serial"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("udp"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("tcp"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("http"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("midi"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("obs"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("store"));
}

TEST_CASE("an unknown or absent capability is treated as loopback-only") {
    // A gate must fail closed: a typo, or a capability added later without
    // touching this list, must not become reachable from the LAN by omission.
    REQUIRE(plugin_capability_needs_loopback(""));
    REQUIRE(plugin_capability_needs_loopback("typo"));
    REQUIRE(plugin_capability_needs_loopback("Fs"));
}

TEST_CASE("inject_lan_urls substitutes the placeholder") {
    const std::string tpl = "window.U=[__SPECTRA_LAN_URLS__];";
    REQUIRE(inject_lan_urls(tpl, {"http://192.168.1.50:4470/"}) ==
            "window.U=[\"http://192.168.1.50:4470/\"];");
    REQUIRE(inject_lan_urls(tpl, {"http://a/", "http://b/"}) ==
            "window.U=[\"http://a/\",\"http://b/\"];");
    REQUIRE(inject_lan_urls(tpl, {}) == "window.U=[];");
}

TEST_CASE("http_response builds a complete response") {
    std::string r = http_response(403, "application/json", "{}");
    REQUIRE(r.find("HTTP/1.1 403") == 0);
    REQUIRE(r.find("Content-Length: 2\r\n") != std::string::npos);
    REQUIRE(r.find("\r\n\r\n{}") != std::string::npos);
}

TEST_CASE("http_response carries extra headers before the blank line") {
    std::string r = http_response(200, "text/html", "<p>x</p>", "Cache-Control: no-store\r\n");
    auto head_end = r.find("\r\n\r\n");
    REQUIRE(head_end != std::string::npos);
    REQUIRE(r.find("Cache-Control: no-store\r\n") < head_end);
    REQUIRE(r.find("Connection: close\r\n") < head_end);
    REQUIRE(r.substr(head_end + 4) == "<p>x</p>");
    // Absent by default: only the token-carrying page opts out of caching.
    REQUIRE(http_response(200, "text/html", "x").find("Cache-Control") == std::string::npos);
}

TEST_CASE("descriptors route requires the header token") {
    REQUIRE(route_request(req("GET", "/api/descriptors"), "T") == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/descriptors", {{"x-spectra-token", "T"}}), "T") ==
            Route::api_descriptors);
}

TEST_CASE("media route requires the header token") {
    REQUIRE(route_request(req("GET", "/api/media", {}, {{"cue", "c1"}}), "T") == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/media", {{"x-spectra-token", "T"}}, {{"cue", "c1"}}), "T")
            == Route::api_media);
}

TEST_CASE("mime types cover audio/video media") {
    REQUIRE(mime_for("loop.wav") == "audio/wav");
    REQUIRE(mime_for("track.mp3") == "audio/mpeg");
    REQUIRE(mime_for("clip.mp4") == "video/mp4");
}

TEST_CASE("GET /api/obs_environment routes with a valid header token") {
    REQUIRE(route_request(req("GET", "/api/obs_environment", {{"x-spectra-token", "T"}}), "T")
            == Route::api_obs_env);
    REQUIRE(route_request(req("GET", "/api/obs_environment", {{"x-spectra-token", "BAD"}}), "T")
            == Route::forbidden);
}

TEST_CASE("GET /api/host_status routes with a valid header token") {
    // What the host could not do at startup, for a panel that was not there to
    // be told: OSC input down because the port was taken. Token-checked like
    // every other read, and NOT loopback-only -- a LAN panel needs to see it
    // too, and a port number is not a secret.
    REQUIRE(route_request(req("GET", "/api/host_status", {{"x-spectra-token", "T"}}), "T")
            == Route::api_host_status);
    REQUIRE(route_request(req("GET", "/api/host_status", {{"x-spectra-token", "BAD"}}), "T")
            == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/host_status"), "T") == Route::forbidden);
    // Unknown /api/ paths stay 404, not the static fallback.
    REQUIRE(route_request(req("GET", "/api/host_statuses", {{"x-spectra-token", "T"}}), "T")
            == Route::not_found);
}

TEST_CASE("client id shape: minted by the panel, used to tag native resources") {
    REQUIRE(client_id_valid("a1b2c3d4"));
    REQUIRE(client_id_valid("panel-2026-08-04-7f3a"));
    REQUIRE_FALSE(client_id_valid(""));                       // untaggable resource
    REQUIRE_FALSE(client_id_valid("has space"));
    REQUIRE_FALSE(client_id_valid("has/slash"));              // it reaches a log line
    REQUIRE_FALSE(client_id_valid("has:colon"));
    REQUIRE_FALSE(client_id_valid(std::string(65, 'a')));     // 64 is the ceiling
    REQUIRE(client_id_valid(std::string(64, 'a')));
}

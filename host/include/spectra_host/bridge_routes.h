// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra_host/bridge_http.h>

namespace spectra::host {

enum class Route { ui_static, api_cmd, api_snapshot, api_events, api_descriptors,
                   api_media, api_obs_env, api_midi_ports, api_plugins, plugin_asset,
                   api_host_status, api_peaks,
                   forbidden, not_found };

// Token: POST /api/cmd and GET /api/snapshot use the X-Spectra-Token header;
// GET /api/events uses ?token= (EventSource cannot set headers). The Host header
// hostname must be 127.0.0.1, localhost, or one of lan_hosts (anti DNS-rebinding;
// lan_hosts are the machine's own enumerated IPv4 addresses). Static files need no
// token (the page carries the token; it is same-origin anyway).
Route route_request(const HttpRequest& r, const std::string& token,
                    const std::vector<std::string>& lan_hosts = {});

// Normalized, confined to ui_root; nullopt if it escapes or does not exist.
// "/" resolves to index.html.
std::optional<std::filesystem::path> resolve_static(const std::filesystem::path& ui_root,
                                                    const std::string& url_path);

// Same confinement as resolve_static, rooted at the plugins folder. The first
// path segment after /plugins/ must be a valid plugin id.
std::optional<std::filesystem::path> resolve_plugin_asset(
    const std::filesystem::path& plugins_root, const std::string& url_path);
std::string mime_for(const std::filesystem::path& p);
std::string inject_token(std::string html, const std::string& token);  // __SPECTRA_TOKEN__

// True for the commands that open a host file dialog or touch the filesystem by
// client-given path; those are gated to loopback in the transport layer.
bool command_needs_loopback(const std::string& cmd);

// The host opens no dialog its caller did not ask for. When a show has a newer
// autosave, the choice belongs to whoever sent the command: absent the key, the
// transport answers `autosave_newer` and the caller re-sends with an answer.
// The key's absence is the question -- `from_autosave: false` is an answer and
// proceeds. A modal here instead waits for a click that only the person at the
// machine can give, and every other loopback caller (a probe, a script, a
// second panel) hangs until then.
bool open_show_needs_autosave_answer(const nlohmann::json& body, bool newer_autosave_exists);

// plugin_call is gated by what the capability reaches, not by the command name.
// Fails closed: only the capabilities known to stay on the network are allowed
// from off-machine clients, so an unknown or misspelled name is loopback-only.
bool plugin_capability_needs_loopback(const std::string& capability);

// One open panel. The panel mints it and sends it on the SSE query and on every
// plugin_call, so a native resource can be tagged with its owner. Same alphabet
// as a plugin id plus uppercase: it ends up in log lines and in map keys, and it
// must never be able to carry a path separator.
bool client_id_valid(const std::string& id);

std::string inject_lan_urls(std::string html, const std::vector<std::string>& urls);  // __SPECTRA_LAN_URLS__
std::string inject_locale(std::string html, const std::string& locale);  // __SPECTRA_LOCALE__
// `extra_headers`, when given, is inserted verbatim and must already end in
// CRLF. Used for the one file that must never be cached: index.html carries the
// session token inside it, and a cached copy is a tab that can never recover.
std::string http_response(int status, const std::string& content_type, const std::string& body,
                          const std::string& extra_headers = "");

}  // namespace spectra::host

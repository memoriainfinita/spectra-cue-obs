// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_routes.h>

namespace spectra::host {

namespace {
bool host_ok(const HttpRequest& r, const std::vector<std::string>& lan_hosts) {
    auto it = r.headers.find("host");
    if (it == r.headers.end()) return false;
    const std::string& raw = it->second;
    std::string name = raw.substr(0, raw.find(':'));   // strip :port
    if (name == "127.0.0.1" || name == "localhost") return true;
    for (const auto& ip : lan_hosts)
        if (name == ip) return true;
    return false;
}
bool header_token_ok(const HttpRequest& r, const std::string& token) {
    auto it = r.headers.find("x-spectra-token");
    return it != r.headers.end() && it->second == token;
}
}  // namespace

Route route_request(const HttpRequest& r, const std::string& token,
                    const std::vector<std::string>& lan_hosts) {
    if (!host_ok(r, lan_hosts)) return Route::forbidden;
    if (r.path == "/api/cmd" && r.method == "POST")
        return header_token_ok(r, token) ? Route::api_cmd : Route::forbidden;
    if (r.path == "/api/snapshot" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_snapshot : Route::forbidden;
    if (r.path == "/api/descriptors" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_descriptors : Route::forbidden;
    if (r.path == "/api/events" && r.method == "GET") {
        auto it = r.query.find("token");
        return (it != r.query.end() && it->second == token) ? Route::api_events
                                                            : Route::forbidden;
    }
    if (r.path == "/api/media" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_media : Route::forbidden;
    if (r.path == "/api/obs_environment" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_obs_env : Route::forbidden;
    if (r.path == "/api/midi_ports" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_midi_ports : Route::forbidden;
    if (r.path.rfind("/api/", 0) == 0) return Route::not_found;
    if (r.method == "GET") return Route::ui_static;
    return Route::not_found;
}

std::optional<std::filesystem::path> resolve_static(const std::filesystem::path& ui_root,
                                                    const std::string& url_path) {
    std::string rel = url_path == "/" ? "index.html" : url_path.substr(1);
    std::error_code ec;
    auto root = std::filesystem::weakly_canonical(ui_root, ec);
    if (ec) return std::nullopt;
    auto full = std::filesystem::weakly_canonical(root / rel, ec);
    if (ec) return std::nullopt;
    // Confinement: the canonical path must start with the canonical root AND
    // continue with a separator (…/ui2/x must not pass for root …/ui).
    auto rs = root.native();
    auto fs = full.native();
    if (fs.size() <= rs.size() || fs.compare(0, rs.size(), rs) != 0) return std::nullopt;
    if (fs[rs.size()] != std::filesystem::path::preferred_separator && fs[rs.size()] != '/')
        return std::nullopt;
    if (!std::filesystem::is_regular_file(full, ec) || ec) return std::nullopt;
    return full;
}

std::string mime_for(const std::filesystem::path& p) {
    auto ext = p.extension().string();
    if (ext == ".html") return "text/html; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") return "text/javascript";
    if (ext == ".css") return "text/css";
    if (ext == ".json") return "application/json";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".wav") return "audio/wav";
    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".m4a" || ext == ".aac") return "audio/mp4";
    if (ext == ".ogg") return "audio/ogg";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".mp4" || ext == ".mov") return "video/mp4";
    if (ext == ".mkv") return "video/x-matroska";
    if (ext == ".webm") return "video/webm";
    return "application/octet-stream";
}

std::string inject_token(std::string html, const std::string& token) {
    const std::string ph = "__SPECTRA_TOKEN__";
    if (auto pos = html.find(ph); pos != std::string::npos) html.replace(pos, ph.size(), token);
    return html;
}

bool command_needs_loopback(const std::string& cmd) {
    return cmd == "open_show" || cmd == "save_show" ||
           cmd == "pick_file" || cmd == "import_media" ||
           cmd == "set_network_port" || cmd == "set_osc_input_port";   // host config: booth-only
}

std::string inject_lan_urls(std::string html, const std::vector<std::string>& urls) {
    std::string list;
    for (std::size_t i = 0; i < urls.size(); ++i) {
        if (i) list += ',';
        list += '"' + urls[i] + '"';
    }
    const std::string ph = "__SPECTRA_LAN_URLS__";
    if (auto pos = html.find(ph); pos != std::string::npos) html.replace(pos, ph.size(), list);
    return html;
}

std::string http_response(int status, const std::string& content_type, const std::string& body) {
    const char* text = status == 200 ? "OK"
                       : status == 403 ? "Forbidden"
                       : status == 404 ? "Not Found"
                       : status == 400 ? "Bad Request" : "";
    return "HTTP/1.1 " + std::to_string(status) + " " + text + "\r\n" +
           "Content-Type: " + content_type + "\r\n" +
           "Content-Length: " + std::to_string(body.size()) + "\r\n" +
           "Connection: close\r\n\r\n" + body;
}

}  // namespace spectra::host

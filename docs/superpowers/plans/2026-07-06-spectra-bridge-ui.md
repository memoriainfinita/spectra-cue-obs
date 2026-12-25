# Plan 3a — Bridge + UI de ejecución: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** HTTP+SSE bridge with session token serving a Preact execution UI (transport +
live cue list) from the OBS plugin, replacing the smoke-test harness.

**Architecture:** Two layers per the spec (`docs/superpowers/specs/2026-07-06-spectra-bridge-ui-design.md`):
a pure-C++ protocol layer (HTTP parse, routing, token, commands, SSE frames, snapshot)
tested without Qt/OBS in the host suite, and a thin Qt transport (`QTcpServer`) compiled
only into the plugin target. The UI is static files served by the bridge itself (same
origin, no CORS), built with vendored Preact+htm, no build step.

**Tech Stack:** C++17, CMake >=3.28, Catch2 v3 + nlohmann/json (vendored in core),
Qt6 Network/Widgets (prebuilt obs-deps), Preact 10 + htm 3 (vendored, MIT), libobs 31.

## Global Constraints

- Every new file starts with `// SPDX-License-Identifier: GPL-3.0` (or `<!-- ... -->` /
  `# ...` for HTML/py). Project license GPL-3.0.
- C++ namespace `spectra::host`. UI strings in English, all through `strings.json`.
  Two deliberate 3a exceptions: the next-action column renders raw enum text (its
  labels belong to the inspector, 3b) and the native `QFileDialog` title/filter live
  on the C++ side (OS dialog, not part of the web UI).
- Host tests never touch Qt, OBS, or CEF. Protocol-layer sources go in BOTH source lists
  of `host/CMakeLists.txt` (tests + plugin); transport sources only in the plugin target.
- CMake is not on PATH: prepend `C:\Program Files\CMake\bin`. Build/test commands
  (from repo root):
  `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`.
  If `host/build` is not configured: `cmake -S host -B host/build` first.
- Commit after every task. Messages in English, conventional prefixes.
- The engine thread owns all Engine calls. Transport marshals per the spec's
  "Cruce de hilos (reglas duras)" section — no exceptions.

---

### Task 1: HTTP request buffer + parser (pure)

**Files:**
- Create: `host/include/spectra_host/bridge_http.h`
- Create: `host/src/bridge_http.cpp`
- Test: `host/tests/test_bridge_http.cpp`
- Modify: `host/CMakeLists.txt` (add `src/bridge_http.cpp` to both source lists,
  `tests/test_bridge_http.cpp` to the test list)

**Interfaces:**
- Consumes: nothing (standalone).
- Produces: `struct HttpRequest { std::string method; std::string path; std::map<std::string,std::string> query; std::map<std::string,std::string> headers; std::string body; }`
  (header keys lowercased, query values percent-decoded) and
  `class HttpRequestBuffer { enum class Status { need_more, ready, too_large, bad }; Status feed(std::string_view chunk); HttpRequest take(); }`
  with `static constexpr std::size_t kMaxRequestBytes = 1 << 20;`. Tasks 2-5 consume
  `HttpRequest`; Task 8 feeds sockets through `HttpRequestBuffer`.

- [ ] **Step 1: Write the failing tests**

`host/tests/test_bridge_http.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/bridge_http.h>

using namespace spectra::host;

TEST_CASE("parses a GET with query and lowercases header keys") {
    HttpRequestBuffer buf;
    auto st = buf.feed("GET /api/events?token=abc%20d HTTP/1.1\r\n"
                       "Host: 127.0.0.1:9\r\nX-Spectra-Token: T\r\n\r\n");
    REQUIRE(st == HttpRequestBuffer::Status::ready);
    HttpRequest r = buf.take();
    REQUIRE(r.method == "GET");
    REQUIRE(r.path == "/api/events");
    REQUIRE(r.query.at("token") == "abc d");
    REQUIRE(r.headers.at("host") == "127.0.0.1:9");
    REQUIRE(r.headers.at("x-spectra-token") == "T");
}

TEST_CASE("buffers fragmented POST until Content-Length is satisfied") {
    HttpRequestBuffer buf;
    REQUIRE(buf.feed("POST /api/cmd HTTP/1.1\r\nContent-Le") ==
            HttpRequestBuffer::Status::need_more);
    REQUIRE(buf.feed("ngth: 12\r\n\r\n{\"cmd\"") ==
            HttpRequestBuffer::Status::need_more);
    REQUIRE(buf.feed(":\"go\"}") == HttpRequestBuffer::Status::ready);
    REQUIRE(buf.take().body == "{\"cmd\":\"go\"}");
}

TEST_CASE("rejects oversized requests") {
    HttpRequestBuffer buf;
    std::string huge = "POST / HTTP/1.1\r\nContent-Length: 2000000\r\n\r\n";
    REQUIRE(buf.feed(huge) == HttpRequestBuffer::Status::too_large);
}

TEST_CASE("rejects a malformed request line") {
    HttpRequestBuffer buf;
    REQUIRE(buf.feed("NONSENSE\r\n\r\n") == HttpRequestBuffer::Status::bad);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug` — Expected: FAIL (bridge_http.h not found).

- [ ] **Step 3: Implement**

`host/include/spectra_host/bridge_http.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <string_view>

namespace spectra::host {

struct HttpRequest {
    std::string method;
    std::string path;                              // sin query string
    std::map<std::string, std::string> query;      // percent-decoded values
    std::map<std::string, std::string> headers;    // lowercased keys
    std::string body;
};

// Incremental per-socket buffer: feed() chunks as they arrive; ready when the
// full head + Content-Length body is in. One request per connection (the
// bridge answers and closes; keep-alive is not needed locally).
class HttpRequestBuffer {
public:
    static constexpr std::size_t kMaxRequestBytes = 1 << 20;  // spec: body size limit
    enum class Status { need_more, ready, too_large, bad };
    Status feed(std::string_view chunk);
    HttpRequest take();  // valid once feed returned ready; resets the buffer

private:
    std::string data_;
    HttpRequest parsed_;
    bool ready_{false};
};

}  // namespace spectra::host
```

`host/src/bridge_http.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_http.h>

#include <algorithm>
#include <cctype>

namespace spectra::host {

namespace {
std::string percent_decode(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) &&
            std::isxdigit((unsigned char)s[i + 2])) {
            out.push_back(static_cast<char>(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16)));
            i += 2;
        } else if (s[i] == '+') {
            out.push_back(' ');
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

void parse_query(std::string_view q, std::map<std::string, std::string>& out) {
    while (!q.empty()) {
        auto amp = q.find('&');
        std::string_view pair = q.substr(0, amp);
        auto eq = pair.find('=');
        if (eq != std::string_view::npos)
            out[percent_decode(pair.substr(0, eq))] = percent_decode(pair.substr(eq + 1));
        else if (!pair.empty())
            out[percent_decode(pair)] = "";
        q = amp == std::string_view::npos ? std::string_view{} : q.substr(amp + 1);
    }
}
}  // namespace

HttpRequestBuffer::Status HttpRequestBuffer::feed(std::string_view chunk) {
    if (ready_) return Status::ready;
    data_.append(chunk);
    if (data_.size() > kMaxRequestBytes) return Status::too_large;

    auto head_end = data_.find("\r\n\r\n");
    if (head_end == std::string::npos) return Status::need_more;

    std::string_view head(data_.data(), head_end);
    auto line_end = head.find("\r\n");
    std::string_view request_line = head.substr(0, line_end);

    auto sp1 = request_line.find(' ');
    auto sp2 = request_line.rfind(' ');
    if (sp1 == std::string_view::npos || sp2 == sp1) return Status::bad;
    HttpRequest r;
    r.method = std::string(request_line.substr(0, sp1));
    std::string_view target = request_line.substr(sp1 + 1, sp2 - sp1 - 1);
    auto qmark = target.find('?');
    r.path = std::string(target.substr(0, qmark));
    if (qmark != std::string_view::npos) parse_query(target.substr(qmark + 1), r.query);

    std::size_t pos = line_end == std::string_view::npos ? head.size() : line_end + 2;
    while (pos < head.size()) {
        auto eol = head.find("\r\n", pos);
        std::string_view line = head.substr(pos, eol == std::string_view::npos ? head.size() - pos
                                                                               : eol - pos);
        auto colon = line.find(':');
        if (colon != std::string_view::npos) {
            std::string key(line.substr(0, colon));
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char c) { return std::tolower(c); });
            std::string_view val = line.substr(colon + 1);
            while (!val.empty() && val.front() == ' ') val.remove_prefix(1);
            r.headers[key] = std::string(val);
        }
        if (eol == std::string_view::npos) break;
        pos = eol + 2;
    }

    std::size_t body_len = 0;
    if (auto it = r.headers.find("content-length"); it != r.headers.end()) {
        try {
            body_len = static_cast<std::size_t>(std::stoull(it->second));
        } catch (...) {
            return Status::bad;
        }
    }
    if (body_len > kMaxRequestBytes) return Status::too_large;
    std::size_t body_start = head_end + 4;
    if (data_.size() - body_start < body_len) return Status::need_more;
    r.body = data_.substr(body_start, body_len);
    parsed_ = std::move(r);
    ready_ = true;
    return Status::ready;
}

HttpRequest HttpRequestBuffer::take() {
    ready_ = false;
    data_.clear();
    return std::move(parsed_);
}

}  // namespace spectra::host
```

CMake: add `src/bridge_http.cpp` after `src/image_cue.cpp` in BOTH lists
(`spectra-host-tests` and `spectra-obs`), and `tests/test_bridge_http.cpp` to the test
list.

- [ ] **Step 4: Run tests, verify pass**

Run: `cmake --build host/build --config Debug` then
`host\build\Debug\spectra-host-tests.exe`.
Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_http.h host/src/bridge_http.cpp host/tests/test_bridge_http.cpp host/CMakeLists.txt
git commit -m "feat(host): incremental HTTP request parser for the bridge"
```

---

### Task 2: Router, token, static-file resolution (pure)

**Files:**
- Create: `host/include/spectra_host/bridge_routes.h`
- Create: `host/src/bridge_routes.cpp`
- Test: `host/tests/test_bridge_routes.cpp`
- Modify: `host/CMakeLists.txt` (both lists + test)

**Interfaces:**
- Consumes: `HttpRequest` (Task 1).
- Produces:
  `enum class Route { ui_static, api_cmd, api_snapshot, api_events, forbidden, not_found };`
  `Route route_request(const HttpRequest&, const std::string& token);`
  `std::optional<std::filesystem::path> resolve_static(const std::filesystem::path& ui_root, const std::string& url_path);`
  `std::string mime_for(const std::filesystem::path&);`
  `std::string inject_token(std::string html, const std::string& token);`
  `std::string http_response(int status, const std::string& content_type, const std::string& body);`
  Task 8 consumes all of these.

- [ ] **Step 1: Write the failing tests**

`host/tests/test_bridge_routes.cpp`:

```cpp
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

TEST_CASE("http_response builds a complete response") {
    std::string r = http_response(403, "application/json", "{}");
    REQUIRE(r.find("HTTP/1.1 403") == 0);
    REQUIRE(r.find("Content-Length: 2\r\n") != std::string::npos);
    REQUIRE(r.find("\r\n\r\n{}") != std::string::npos);
}
```

- [ ] **Step 2: Run to verify failure** — build fails (missing header). 

- [ ] **Step 3: Implement**

`host/include/spectra_host/bridge_routes.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <optional>
#include <string>

#include <spectra_host/bridge_http.h>

namespace spectra::host {

enum class Route { ui_static, api_cmd, api_snapshot, api_events, forbidden, not_found };

// Token: POST /api/cmd and GET /api/snapshot use the X-Spectra-Token header;
// GET /api/events uses ?token= (EventSource cannot set headers). Host header
// must be 127.0.0.1[:port] (anti DNS-rebinding). Static files need no token
// (the page carries the token; it is same-origin anyway).
Route route_request(const HttpRequest& r, const std::string& token);

// Normalized, confined to ui_root; nullopt if it escapes or does not exist.
// "/" resolves to index.html.
std::optional<std::filesystem::path> resolve_static(const std::filesystem::path& ui_root,
                                                    const std::string& url_path);
std::string mime_for(const std::filesystem::path& p);
std::string inject_token(std::string html, const std::string& token);  // __SPECTRA_TOKEN__
std::string http_response(int status, const std::string& content_type, const std::string& body);

}  // namespace spectra::host
```

`host/src/bridge_routes.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_routes.h>

namespace spectra::host {

namespace {
bool host_ok(const HttpRequest& r) {
    auto it = r.headers.find("host");
    if (it == r.headers.end()) return false;
    const std::string& h = it->second;
    return h == "127.0.0.1" || h.rfind("127.0.0.1:", 0) == 0;
}
bool header_token_ok(const HttpRequest& r, const std::string& token) {
    auto it = r.headers.find("x-spectra-token");
    return it != r.headers.end() && it->second == token;
}
}  // namespace

Route route_request(const HttpRequest& r, const std::string& token) {
    if (!host_ok(r)) return Route::forbidden;
    if (r.path == "/api/cmd" && r.method == "POST")
        return header_token_ok(r, token) ? Route::api_cmd : Route::forbidden;
    if (r.path == "/api/snapshot" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_snapshot : Route::forbidden;
    if (r.path == "/api/events" && r.method == "GET") {
        auto it = r.query.find("token");
        return (it != r.query.end() && it->second == token) ? Route::api_events
                                                            : Route::forbidden;
    }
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
    return "application/octet-stream";
}

std::string inject_token(std::string html, const std::string& token) {
    const std::string ph = "__SPECTRA_TOKEN__";
    if (auto pos = html.find(ph); pos != std::string::npos) html.replace(pos, ph.size(), token);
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
```

CMake: `src/bridge_routes.cpp` to both lists; `tests/test_bridge_routes.cpp` to tests.

- [ ] **Step 4: Build + run full suite** — Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/tests/test_bridge_routes.cpp host/CMakeLists.txt
git commit -m "feat(host): bridge router with token, host check and confined statics"
```

---

### Task 3: Commands (parse + apply on Engine) (pure)

**Files:**
- Create: `host/include/spectra_host/bridge_commands.h`
- Create: `host/src/bridge_commands.cpp`
- Test: `host/tests/test_bridge_commands.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `spectra::Engine` (core), `spectra::load_show` (`show_io.h`).
- Produces:
  `struct CommandResult { bool ok{false}; std::string error; };`
  `CommandResult apply_command(spectra::Engine&, const nlohmann::json& body);` —
  handles go/panic/pause/resume/select/stop_cue/preview_cue; returns
  `{false, "unknown command"}` for anything else **including open_show** (the transport
  intercepts open_show before calling this).
  `CommandResult open_show_on_engine(spectra::Engine&, const std::filesystem::path&);` —
  load + `load_show` + playhead to first cue of active list (user decision). Task 8
  calls both on the engine thread. `nlohmann::json result_json(const CommandResult&)` →
  `{"ok":true}` / `{"ok":false,"error":...}`.

- [ ] **Step 1: Write the failing tests**

`host/tests/test_bridge_commands.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include <spectra_host/bridge_commands.h>

#include <filesystem>

using namespace spectra;
using namespace spectra::host;

// Engine with an empty registry: unknown cue-types produce no media and finish
// immediately, which is enough to observe transport state transitions.
struct EngineFixture {
    class Clk : public Clock {
    public:
        Ms now() const override { return t; }
        Ms t{0};
    } clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
};

static Show two_cue_show() {
    Show s;
    s.name = "P";
    CueList l;
    l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    Cue b = Cue::make("2", "audio"); b.id = "c2";
    l.cues = {a, b};
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}

TEST_CASE("select, pause and resume commands reach the engine") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.engine, {{"cmd", "select"}, {"cue_id", "c2"}}).ok);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == "c2");
    REQUIRE(apply_command(f.engine, {{"cmd", "pause"}}).ok);
    REQUIRE(f.engine.snapshot().transport_paused);
    REQUIRE(apply_command(f.engine, {{"cmd", "resume"}}).ok);
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);
}

TEST_CASE("go and panic are accepted") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.engine, {{"cmd", "select"}, {"cue_id", "c1"}}).ok);
    REQUIRE(apply_command(f.engine, {{"cmd", "go"}}).ok);
    REQUIRE(apply_command(f.engine, {{"cmd", "panic"}}).ok);
}

TEST_CASE("malformed and unknown commands fail without throwing") {
    EngineFixture f;
    REQUIRE_FALSE(apply_command(f.engine, {{"cmd", "frobnicate"}}).ok);
    REQUIRE_FALSE(apply_command(f.engine, {{"nope", 1}}).ok);
    REQUIRE_FALSE(apply_command(f.engine, {{"cmd", "select"}}).ok);   // missing cue_id
    REQUIRE_FALSE(apply_command(f.engine, {{"cmd", "open_show"}}).ok); // transport-only
}

TEST_CASE("open_show_on_engine loads and arms the first cue") {
    EngineFixture f;
    auto path = std::filesystem::path(SPECTRA_HOST_DATA_DIR) / "test-show.spectra";
    CommandResult r = open_show_on_engine(f.engine, path);
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id ==
            f.engine.show().active_list()->cues.front().id);
    CommandResult bad = open_show_on_engine(f.engine, "Z:/no/such.spectra");
    REQUIRE_FALSE(bad.ok);
    REQUIRE_FALSE(bad.error.empty());
}
```

- [ ] **Step 2: Verify failure** — build fails.

- [ ] **Step 3: Implement**

`host/include/spectra_host/bridge_commands.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

namespace spectra { class Engine; }

namespace spectra::host {

struct CommandResult {
    bool ok{false};
    std::string error;
};

// Runs ON THE ENGINE THREAD (the transport posts it). ok=true means accepted
// and executed against the engine's queue semantics; outcomes still travel as
// events (spec: the UI never assumes success). open_show is transport-only
// (needs the Qt file dialog) and is rejected here.
CommandResult apply_command(spectra::Engine& engine, const nlohmann::json& body);

// Load + Engine::load_show + playhead to the first cue of the active list
// (user decision: QLab behavior). Runs on the engine thread.
CommandResult open_show_on_engine(spectra::Engine& engine, const std::filesystem::path& path);

nlohmann::json result_json(const CommandResult& r);

}  // namespace spectra::host
```

`host/src/bridge_commands.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_commands.h>

#include <spectra/engine.h>
#include <spectra/show_io.h>

namespace spectra::host {

CommandResult apply_command(spectra::Engine& engine, const nlohmann::json& body) {
    try {
        if (!body.is_object() || !body.contains("cmd") || !body["cmd"].is_string())
            return {false, "missing cmd"};
        const std::string cmd = body["cmd"].get<std::string>();
        auto need_cue = [&]() -> std::string {
            return body.value("cue_id", std::string());
        };
        if (cmd == "go") { engine.go(); return {true, {}}; }
        if (cmd == "panic") { engine.panic(); return {true, {}}; }
        if (cmd == "pause") { engine.pause_all(); return {true, {}}; }
        if (cmd == "resume") { engine.resume_all(); return {true, {}}; }
        if (cmd == "select") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.select(id);
            return {true, {}};
        }
        if (cmd == "stop_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.stop(id);
            return {true, {}};
        }
        if (cmd == "preview_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.preview(id);
            return {true, {}};
        }
        return {false, "unknown command"};
    } catch (const std::exception& ex) {
        return {false, ex.what()};   // no exception escapes the protocol layer (spec §5)
    } catch (...) {
        return {false, "unknown error"};
    }
}

CommandResult open_show_on_engine(spectra::Engine& engine, const std::filesystem::path& path) {
    auto res = spectra::load_show(path);
    if (!res.ok) return {false, res.error.empty() ? "load failed" : res.error};
    engine.load_show(std::move(res.show));
    if (auto* list = engine.show().active_list())
        if (!list->cues.empty()) engine.select(list->cues.front().id);
    return {true, {}};
}

nlohmann::json result_json(const CommandResult& r) {
    if (r.ok) return {{"ok", true}};
    return {{"ok", false}, {"error", r.error}};
}

}  // namespace spectra::host
```

CMake: `src/bridge_commands.cpp` to both lists; test to test list.

- [ ] **Step 4: Build + run full suite** — Expected: pass. (`Cue::make` exists —
  it is used by `test_audio_cue.cpp:13`. `SPECTRA_HOST_DATA_DIR` is already a compile
  definition of the test target.)

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_commands.h host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp host/CMakeLists.txt
git commit -m "feat(host): bridge command parsing and engine-thread application"
```

---

### Task 4: SSE frames, event ids, progress throttle (pure)

**Files:**
- Create: `host/include/spectra_host/bridge_events.h`
- Create: `host/src/bridge_events.cpp`
- Test: `host/tests/test_bridge_events.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `spectra::Event` (`events.h:51-59`), `event_type_name`.
- Produces:
  `std::string sse_frame(const spectra::Event&, std::uint64_t id);` → `"id: N\ndata: {json}\n\n"`
  with json fields `type,cue_id,list_id,message,progress,position,time` (position/time in ms).
  `class ProgressThrottle { public: bool allow(const spectra::Event&); };` — passes
  non-progress events always; `cue_progress` at most every 100 ms per cue (uses
  `Event.time`). Task 8 consumes both.

- [ ] **Step 1: Write the failing tests**

`host/tests/test_bridge_events.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <nlohmann/json.hpp>
#include <spectra_host/bridge_events.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("sse_frame carries id and the full event as json") {
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = "c2"; e.list_id = "L"; e.time = Ms{1500};
    std::string f = sse_frame(e, 7);
    REQUIRE(f.rfind("id: 7\ndata: ", 0) == 0);
    REQUIRE(f.substr(f.size() - 2) == "\n\n");
    auto j = nlohmann::json::parse(f.substr(f.find("data: ") + 6));
    REQUIRE(j["type"] == "playhead_moved");
    REQUIRE(j["cue_id"] == "c2");
    REQUIRE(j["list_id"] == "L");
    REQUIRE(j["time"] == 1500);
}

TEST_CASE("progress throttles to 10 Hz per cue, independent per cue") {
    ProgressThrottle th;
    auto prog = [](const char* id, long long t) {
        Event e; e.type = EventType::cue_progress; e.cue_id = id; e.time = Ms{t};
        return e;
    };
    REQUIRE(th.allow(prog("a", 0)));
    REQUIRE_FALSE(th.allow(prog("a", 50)));
    REQUIRE(th.allow(prog("b", 50)));      // other cue: own budget
    REQUIRE(th.allow(prog("a", 100)));
    Event started; started.type = EventType::cue_started; started.cue_id = "a";
    REQUIRE(th.allow(started));             // non-progress always passes
}
```

- [ ] **Step 2: Verify failure** — build fails.

- [ ] **Step 3: Implement**

`host/include/spectra_host/bridge_events.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <map>
#include <string>

#include <spectra/events.h>

namespace spectra::host {

// One SSE frame per core event. ids are sequential and informational only:
// Last-Event-ID is ignored, reconnection always resyncs via snapshot (spec).
std::string sse_frame(const spectra::Event& e, std::uint64_t id);

// cue_progress at most every 100 ms per cue (Event.time is engine time);
// everything else passes. Owned by the transport, used on the server thread.
class ProgressThrottle {
public:
    bool allow(const spectra::Event& e);

private:
    std::map<std::string, spectra::Ms> last_;
};

}  // namespace spectra::host
```

`host/src/bridge_events.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_events.h>

#include <nlohmann/json.hpp>

namespace spectra::host {

std::string sse_frame(const spectra::Event& e, std::uint64_t id) {
    nlohmann::json j = {
        {"type", spectra::event_type_name(e.type)},
        {"cue_id", e.cue_id},
        {"list_id", e.list_id},
        {"message", e.message},
        {"progress", e.progress},
        {"position", e.position.count()},
        {"time", e.time.count()},
    };
    return "id: " + std::to_string(id) + "\ndata: " + j.dump() + "\n\n";
}

bool ProgressThrottle::allow(const spectra::Event& e) {
    if (e.type != spectra::EventType::cue_progress) return true;
    auto it = last_.find(e.cue_id);
    if (it != last_.end() && e.time - it->second < spectra::Ms{100}) return false;
    last_[e.cue_id] = e.time;
    return true;
}

}  // namespace spectra::host
```

CMake: both lists + test.

- [ ] **Step 4: Build + run suite** — Expected: pass.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_events.h host/src/bridge_events.cpp host/tests/test_bridge_events.cpp host/CMakeLists.txt
git commit -m "feat(host): SSE frame serialization and per-cue progress throttle"
```

---

### Task 5: Snapshot composition (pure)

**Files:**
- Create: `host/include/spectra_host/bridge_snapshot.h`
- Create: `host/src/bridge_snapshot.cpp`
- Test: `host/tests/test_bridge_snapshot.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `Engine::snapshot()` (`engine.h:102`), `spectra::show_to_json`
  (`show_io.h:21`), `Engine::cue_duration` (`engine.h:88`).
- Produces: `nlohmann::json snapshot_json(spectra::Engine&);` with keys
  `show` (full show json, show-file schema), `live` (array of
  `{cue_id, state, paused}`, state as string `idle|pre_waiting|running|post_waiting|done`),
  `playheads` (object list_id → cue_id), `active_list_id`, `broken` (array),
  `transport_paused` (bool), `durations` (object cue_id → ms, only known ones).
  Runs on the engine thread (Task 8 posts it).

- [ ] **Step 1: Write the failing tests**

`host/tests/test_bridge_snapshot.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra_host/audio_cue.h>
#include <spectra_host/bridge_snapshot.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

namespace {
struct Fixture {
    class Clk : public Clock {
    public:
        Ms now() const override { return t; }
        Ms t{0};
    } clock;
    CueTypeRegistry registry;
    EventBus bus;
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    Fixture() {
        registry.register_type(std::make_shared<AudioCueType>(obs, pool, MonitoringType::none));
    }
    Engine engine{clock, registry, bus};
};
}  // namespace

TEST_CASE("snapshot carries show, playheads, transport and durations") {
    Fixture f;
    f.obs.probe_table["a.wav"] = Ms{2000};
    Show s;
    s.name = "SnapShow";
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    l.cues = {a};
    s.lists = {l};
    s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    f.engine.select("c1");
    f.engine.pause_all();

    auto j = snapshot_json(f.engine);
    REQUIRE(j["show"]["name"] == "SnapShow");
    REQUIRE(j["show"]["lists"][0]["cues"][0]["id"] == "c1");
    REQUIRE(j["playheads"]["L"] == "c1");
    REQUIRE(j["active_list_id"] == "L");
    REQUIRE(j["transport_paused"] == true);
    REQUIRE(j["durations"]["c1"] == 2000);
    REQUIRE(j["live"].is_array());
    REQUIRE(j["broken"].is_array());
}

TEST_CASE("running instance appears in live with its state") {
    Fixture f;
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    a.params = {{"play_count", 0}};   // loop: stays running
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    f.engine.select("c1");
    f.engine.go();
    auto j = snapshot_json(f.engine);
    bool found = false;
    for (auto& e : j["live"])
        if (e["cue_id"] == "c1" && e["state"] == "running" && e["paused"] == false)
            found = true;
    REQUIRE(found);
}
```

- [ ] **Step 2: Verify failure** — build fails.

- [ ] **Step 3: Implement**

`host/include/spectra_host/bridge_snapshot.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <nlohmann/json.hpp>

namespace spectra { class Engine; }

namespace spectra::host {

// Full resync document (spec: Snapshot). Composed ON THE ENGINE THREAD.
nlohmann::json snapshot_json(spectra::Engine& engine);

}  // namespace spectra::host
```

`host/src/bridge_snapshot.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_snapshot.h>

#include <spectra/engine.h>
#include <spectra/show_io.h>

namespace spectra::host {

namespace {
const char* state_name(spectra::CueState s) {
    switch (s) {
    case spectra::CueState::idle: return "idle";
    case spectra::CueState::pre_waiting: return "pre_waiting";
    case spectra::CueState::running: return "running";
    case spectra::CueState::post_waiting: return "post_waiting";
    case spectra::CueState::done: return "done";
    }
    return "unknown";
}

void collect_durations(spectra::Engine& e, const std::vector<spectra::Cue>& cues,
                       nlohmann::json& out) {
    for (const auto& c : cues) {
        if (auto d = e.cue_duration(c.id)) out[c.id] = d->count();
        collect_durations(e, c.children, out);
    }
}
}  // namespace

nlohmann::json snapshot_json(spectra::Engine& engine) {
    auto snap = engine.snapshot();
    nlohmann::json j;
    j["show"] = spectra::show_to_json(engine.show());
    j["live"] = nlohmann::json::array();
    for (const auto& l : snap.live)
        j["live"].push_back({{"cue_id", l.cue_id},
                             {"state", state_name(l.state)},
                             {"paused", l.paused}});
    j["playheads"] = nlohmann::json::object();
    for (const auto& [list_id, cue_id] : snap.playheads) j["playheads"][list_id] = cue_id;
    j["active_list_id"] = snap.active_list_id;
    j["broken"] = snap.broken;
    j["transport_paused"] = snap.transport_paused;
    j["durations"] = nlohmann::json::object();
    for (const auto& list : engine.show().lists) collect_durations(engine, list.cues, j["durations"]);
    return j;
}

}  // namespace spectra::host
```

CMake: both lists + test.

- [ ] **Step 4: Build + run suite** — Expected: pass.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_snapshot.h host/src/bridge_snapshot.cpp host/tests/test_bridge_snapshot.cpp host/CMakeLists.txt
git commit -m "feat(host): snapshot composition (show + live + durations)"
```

---

### Task 6: UI shell — statics, vendor, api/store, dev server

**Files:**
- Create: `host/data/ui/index.html`, `host/data/ui/styles.css`,
  `host/data/ui/strings.json`, `host/data/ui/api.js`, `host/data/ui/store.js`
- Create (download): `host/data/ui/vendor/preact.mjs`, `host/data/ui/vendor/htm.mjs`,
  `host/data/ui/vendor/LICENSE-preact`, `host/data/ui/vendor/LICENSE-htm`
- Create: `host/tools/dev_server.py`

**Interfaces:**
- Consumes: bridge endpoints (`/api/cmd`, `/api/snapshot`, `/api/events`) and
  `window.SPECTRA_TOKEN`.
- Produces: `api.js` exports `postCmd(cmd, args?) -> Promise<{ok,error?}>`,
  `fetchSnapshot() -> Promise<snapshot>`, `connectEvents(onEvent, onOpen, onError) -> EventSource`;
  `store.js` exports `createStore()` with `{ getState(), subscribe(fn), applySnapshot(snap), applyEvent(ev), setConnected(bool) }`.
  Task 7 consumes both.

- [ ] **Step 1: Vendor Preact + htm (pinned versions, with licenses)**

```bash
mkdir -p host/data/ui/vendor
curl -fsSL https://unpkg.com/preact@10.19.3/dist/preact.module.js -o host/data/ui/vendor/preact.mjs
curl -fsSL https://unpkg.com/htm@3.1.1/dist/htm.module.js -o host/data/ui/vendor/htm.mjs
curl -fsSL https://raw.githubusercontent.com/preactjs/preact/main/LICENSE -o host/data/ui/vendor/LICENSE-preact
curl -fsSL https://raw.githubusercontent.com/developit/htm/master/LICENSE -o host/data/ui/vendor/LICENSE-htm
```

Verify: each `.mjs` non-empty and starts with JS (not an HTML error page).

- [ ] **Step 2: Write index.html, styles.css, strings.json**

`host/data/ui/index.html`:

```html
<!-- SPDX-License-Identifier: GPL-3.0 -->
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>Spectra</title>
  <link rel="stylesheet" href="/styles.css">
  <script>window.SPECTRA_TOKEN = "__SPECTRA_TOKEN__";</script>
</head>
<body>
  <div id="root"></div>
  <script type="module" src="/app.js"></script>
</body>
</html>
```

`host/data/ui/strings.json`:

```json
{
  "app_title": "Spectra",
  "go": "GO",
  "panic": "PANIC",
  "pause": "Pause",
  "resume": "Resume",
  "open_show": "Open",
  "no_show": "No show loaded",
  "reconnecting": "Reconnecting…",
  "col_number": "#",
  "col_name": "Name",
  "col_target": "Target",
  "col_prewait": "Pre",
  "col_duration": "Duration",
  "col_postwait": "Post",
  "col_next": "Next",
  "badge_broken": "broken",
  "badge_disarmed": "disarmed",
  "preview": "Preview",
  "stop": "Stop"
}
```

`host/data/ui/styles.css` (dark, dense, QLab-like; complete file):

```css
/* SPDX-License-Identifier: GPL-3.0 */
:root {
  --bg: #16181d; --panel: #1f232b; --row: #23272f; --row-alt: #202430;
  --text: #d7dae0; --dim: #8a8f99; --accent: #d8a531; --running: #3fa650;
  --broken: #c04040; --playhead: #2c4a7c; --border: #30343d;
}
* { box-sizing: border-box; margin: 0; }
html, body, #root { height: 100%; }
body { background: var(--bg); color: var(--text);
  font: 13px/1.45 "Segoe UI", system-ui, sans-serif; }
.app { display: flex; flex-direction: column; height: 100%; }

.transport { display: flex; align-items: center; gap: 8px;
  padding: 8px 10px; background: var(--panel); border-bottom: 1px solid var(--border); }
.transport button { background: var(--row); color: var(--text);
  border: 1px solid var(--border); border-radius: 4px; padding: 6px 14px;
  font-size: 13px; cursor: pointer; }
.transport button:hover { border-color: var(--accent); }
.transport .go { font-weight: 700; font-size: 15px; padding: 6px 26px;
  color: #101010; background: var(--accent); border-color: var(--accent); }
.transport .panic { color: #fff; background: var(--broken); border-color: var(--broken); }
.transport .paused-on { background: var(--playhead); color: #fff; }
.transport .show-name { margin-left: auto; color: var(--dim); }
.transport .conn { color: var(--broken); font-weight: 600; }

.cuelist { flex: 1; overflow-y: auto; }
table { width: 100%; border-collapse: collapse; }
th { position: sticky; top: 0; background: var(--panel); color: var(--dim);
  text-align: left; font-weight: 600; padding: 5px 8px;
  border-bottom: 1px solid var(--border); }
td { padding: 4px 8px; border-bottom: 1px solid var(--border); }
tr.cue { background: var(--row); cursor: default; position: relative; }
tr.cue:nth-child(odd) { background: var(--row-alt); }
tr.cue.playhead { background: var(--playhead); }
tr.cue.running td:first-child { color: var(--running); font-weight: 700; }
tr.cue .progress { position: absolute; left: 0; bottom: 0; height: 2px;
  background: var(--running); }
.badge { font-size: 10px; padding: 1px 5px; border-radius: 3px; margin-left: 6px; }
.badge.broken { background: var(--broken); color: #fff; }
.badge.disarmed { background: var(--dim); color: #101010; }
.group-toggle { cursor: pointer; margin-right: 4px; color: var(--dim); }
td.actions { white-space: nowrap; text-align: right; }
td.actions button { background: none; border: none; color: var(--dim);
  cursor: pointer; font-size: 11px; padding: 0 3px; visibility: hidden; }
tr.cue:hover td.actions button { visibility: visible; }
td.actions button:hover { color: var(--text); }
.indent { display: inline-block; }
.empty { display: flex; flex-direction: column; align-items: center;
  justify-content: center; height: 100%; gap: 12px; color: var(--dim); }
```

- [ ] **Step 3: Write api.js and store.js**

`host/data/ui/api.js`:

```js
// SPDX-License-Identifier: GPL-3.0
const TOKEN = window.SPECTRA_TOKEN;

export async function postCmd(cmd, args = {}) {
  try {
    const res = await fetch("/api/cmd", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-Spectra-Token": TOKEN },
      body: JSON.stringify({ cmd, ...args }),
    });
    return await res.json();
  } catch (e) {
    return { ok: false, error: String(e) };
  }
}

export async function fetchSnapshot() {
  const res = await fetch("/api/snapshot", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("snapshot " + res.status);
  return res.json();
}

// Order matters (spec): connect SSE FIRST, then snapshot, then apply buffered
// events. Events are absolute states, so replay over the snapshot is idempotent.
export function connectEvents(onEvent, onOpen, onError) {
  const es = new EventSource("/api/events?token=" + encodeURIComponent(TOKEN));
  es.onmessage = (m) => onEvent(JSON.parse(m.data));
  es.onopen = onOpen;
  es.onerror = onError;   // EventSource auto-reconnects; onopen fires again
  return es;
}

export async function loadStrings() {
  const res = await fetch("/strings.json");
  return res.json();
}
```

`host/data/ui/store.js`:

```js
// SPDX-License-Identifier: GPL-3.0
// Single store: snapshot + events applied on top. No show logic here — the
// core is the single source of truth; this only mirrors it.
export function createStore() {
  let state = {
    connected: false,
    show: null,               // show-file schema (lists[].cues[] tree)
    playheads: {},            // list_id -> cue_id
    activeListId: "",
    live: {},                 // cue_id -> { state, paused, progress }
    broken: new Set(),
    transportPaused: false,
    durations: {},            // cue_id -> ms
    collapsed: new Set(),     // UI-only: collapsed group ids
  };
  const subs = new Set();
  const notify = () => subs.forEach((fn) => fn(state));

  return {
    getState: () => state,
    subscribe(fn) { subs.add(fn); return () => subs.delete(fn); },
    setConnected(c) { state = { ...state, connected: c }; notify(); },
    toggleCollapsed(id) {
      const collapsed = new Set(state.collapsed);
      collapsed.has(id) ? collapsed.delete(id) : collapsed.add(id);
      state = { ...state, collapsed }; notify();
    },
    applySnapshot(snap) {
      const live = {};
      for (const l of snap.live) live[l.cue_id] = { state: l.state, paused: l.paused, progress: 0 };
      state = {
        ...state,
        show: snap.show,
        playheads: snap.playheads,
        activeListId: snap.active_list_id,
        live,
        broken: new Set(snap.broken),
        transportPaused: snap.transport_paused,
        durations: snap.durations,
      };
      notify();
    },
    applyEvent(ev) {
      const live = { ...state.live };
      const broken = state.broken;
      switch (ev.type) {
        case "cue_started":
          live[ev.cue_id] = { state: "running", paused: false, progress: 0 };
          break;
        case "cue_stopped":
        case "cue_finished":
          delete live[ev.cue_id];
          break;
        case "cue_progress":
          // Creates the entry if absent: events are absolute states, so a
          // missed cue_started self-heals on the next progress tick.
          live[ev.cue_id] = { state: "running", paused: false,
                              ...(live[ev.cue_id] || {}), progress: ev.progress };
          break;
        case "cue_paused":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], paused: true };
          break;
        case "cue_resumed":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], paused: false };
          break;
        case "cue_broken": {
          const b = new Set(broken); b.add(ev.cue_id);
          state = { ...state, broken: b }; notify(); return;
        }
        case "playhead_moved": {
          const playheads = { ...state.playheads, [ev.list_id]: ev.cue_id };
          state = { ...state, playheads }; notify(); return;
        }
        case "transport_paused": state = { ...state, transportPaused: true }; notify(); return;
        case "transport_resumed": state = { ...state, transportPaused: false }; notify(); return;
        case "panic": return;   // cues keep fading; each cue_stopped clears its row

        case "show_loaded": return;   // caller refetches the snapshot
        default: return;              // show_edited etc.: 3b
      }
      state = { ...state, live }; notify();
    },
  };
}
```

- [ ] **Step 4: Write the dev server (browser testing without OBS, spec §6)**

`host/tools/dev_server.py` (run: `python host/tools/dev_server.py`, open
`http://127.0.0.1:8765/`):

```python
# SPDX-License-Identifier: GPL-3.0
# Dev-only stand-in for the bridge: serves host/data/ui with a fake token,
# a canned snapshot and a slow SSE heartbeat, so the UI runs in a normal
# browser without OBS. Not part of the plugin.
import http.server, json, os, time

UI = os.path.join(os.path.dirname(__file__), "..", "data", "ui")
TOKEN = "devtoken"
SNAPSHOT = {
    "show": {"format_version": 1, "name": "Dev Show", "active_list_id": "L",
             "lists": [{"id": "L", "name": "Main", "cart_layout": [], "cues": [
                 {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
                  "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {}},
                 {"id": "c2", "number": "2", "name": "Titles", "type": "video",
                  "target": "video/clip.mp4", "pre_wait_ms": 500, "post_wait_ms": 0,
                  "next_action": "trigger_after_end", "armed": True, "group_mode": "none",
                  "children": [], "params": {}}]}]},
    "live": [], "playheads": {"L": "c1"}, "active_list_id": "L",
    "broken": ["c2"], "transport_paused": False, "durations": {"c1": 4000},
}

class H(http.server.SimpleHTTPRequestHandler):
    # On Windows, mimetypes may map .js to text/plain via the registry, which
    # blocks ES modules. Pin the ones the UI needs.
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".js": "text/javascript", ".mjs": "text/javascript",
                      ".json": "application/json"}

    def __init__(self, *a, **kw):
        super().__init__(*a, directory=UI, **kw)

    def do_GET(self):
        if self.path.startswith("/api/snapshot"):
            body = json.dumps(SNAPSHOT).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        elif self.path.startswith("/api/events"):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.end_headers()
            i = 0
            try:
                while True:
                    ev = {"type": "cue_progress", "cue_id": "c1", "list_id": "L",
                          "message": "", "progress": (i % 40) / 40.0,
                          "position": i * 100, "time": i * 100}
                    self.wfile.write(f"id: {i}\ndata: {json.dumps(ev)}\n\n".encode())
                    self.wfile.flush(); i += 1; time.sleep(0.5)
            except (BrokenPipeError, ConnectionAbortedError):
                pass
        elif self.path == "/":
            with open(os.path.join(UI, "index.html"), encoding="utf-8") as f:
                body = f.read().replace("__SPECTRA_TOKEN__", TOKEN).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        else:
            super().do_GET()

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        print("cmd:", self.rfile.read(n).decode())
        body = b'{"ok":true}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

if __name__ == "__main__":
    http.server.ThreadingHTTPServer(("127.0.0.1", 8765), H).serve_forever()
```

- [ ] **Step 5: Verify in a browser**

Run `python host/tools/dev_server.py`, open `http://127.0.0.1:8765/`. Expected at this
point (no app.js yet): blank page whose only console error is a 404 for `/app.js`;
view-source shows the token injected in place of `__SPECTRA_TOKEN__` and `/styles.css`
loads. Full check happens in Task 7.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui host/tools/dev_server.py
git commit -m "feat(ui): static shell, vendored preact/htm, api and store modules, dev server"
```

---

### Task 7: UI app — transport bar, cue list, keyboard

**Files:**
- Create: `host/data/ui/app.js`

**Interfaces:**
- Consumes: `api.js` (`postCmd`, `fetchSnapshot`, `connectEvents`, `loadStrings`),
  `store.js` (`createStore`), vendor Preact/htm.
- Produces: the complete 3a UI. No exports.

- [ ] **Step 1: Write app.js**

`host/data/ui/app.js`:

```js
// SPDX-License-Identifier: GPL-3.0
import { h, render } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd, fetchSnapshot, connectEvents, loadStrings } from "/api.js";
import { createStore } from "/store.js";

const html = htm.bind(h);
const store = createStore();
let S = {};   // strings

function fmtMs(ms) {
  if (ms == null) return "";
  const s = ms / 1000;
  return s >= 60 ? `${Math.floor(s / 60)}:${String((s % 60).toFixed(1)).padStart(4, "0")}`
                 : s.toFixed(1) + "s";
}

function Transport({ st }) {
  const paused = st.transportPaused;
  return html`<div class="transport">
    <button class="go" onClick=${() => postCmd("go")}>${S.go}</button>
    <button class="panic" onClick=${() => postCmd("panic")}>${S.panic}</button>
    <button class=${paused ? "paused-on" : ""}
      onClick=${() => postCmd(paused ? "resume" : "pause")}>
      ${paused ? S.resume : S.pause}</button>
    <button onClick=${() => postCmd("open_show")}>${S.open_show}</button>
    <span class="show-name">${st.show ? st.show.name : S.no_show}</span>
    ${st.connected ? null : html`<span class="conn">${S.reconnecting}</span>`}
  </div>`;
}

function CueRow({ cue, st, depth }) {
  const live = st.live[cue.id];
  const isPlayhead = st.playheads[st.activeListId] === cue.id;
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  const collapsed = st.collapsed.has(cue.id);
  const cls = ["cue", isPlayhead ? "playhead" : "", live ? "running" : ""].join(" ");
  return html`
    <tr class=${cls} onClick=${() => postCmd("select", { cue_id: cue.id })}>
      <td>
        <span class="indent" style=${`width:${depth * 16}px`}></span>
        ${isGroup ? html`<span class="group-toggle"
            onClick=${(e) => { e.stopPropagation(); store.toggleCollapsed(cue.id); }}>
            ${collapsed ? "▸" : "▾"}</span>` : null}
        ${cue.number}
        ${live && live.progress > 0 ? html`<div class="progress"
            style=${`width:${(live.progress * 100).toFixed(1)}%`}></div>` : null}
      </td>
      <td>${cue.name}
        ${st.broken.has(cue.id) ? html`<span class="badge broken">${S.badge_broken}</span>` : null}
        ${cue.armed === false ? html`<span class="badge disarmed">${S.badge_disarmed}</span>` : null}
      </td>
      <td>${cue.target || ""}</td>
      <td>${fmtMs(cue.pre_wait_ms)}</td>
      <td>${fmtMs(st.durations[cue.id])}</td>
      <td>${fmtMs(cue.post_wait_ms)}</td>
      <td>${(cue.next_action || "").replaceAll("_", " ")}</td>
      <td class="actions">
        <button title=${S.preview}
          onClick=${(e) => { e.stopPropagation(); postCmd("preview_cue", { cue_id: cue.id }); }}>▶</button>
        <button title=${S.stop}
          onClick=${(e) => { e.stopPropagation(); postCmd("stop_cue", { cue_id: cue.id }); }}>■</button>
      </td>
    </tr>
    ${isGroup && !collapsed
      ? cue.children.map((ch) => html`<${CueRow} cue=${ch} st=${st} depth=${depth + 1} />`)
      : null}`;
}

function CueList({ st }) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  if (!list) return html`<div class="empty">
      <div>${S.no_show}</div>
      <button onClick=${() => postCmd("open_show")}>${S.open_show}</button>
    </div>`;
  return html`<div class="cuelist"><table>
    <thead><tr>
      <th>${S.col_number}</th><th>${S.col_name}</th><th>${S.col_target}</th>
      <th>${S.col_prewait}</th><th>${S.col_duration}</th>
      <th>${S.col_postwait}</th><th>${S.col_next}</th><th></th>
    </tr></thead>
    <tbody>${list.cues.map((c) => html`<${CueRow} cue=${c} st=${st} depth=${0} />`)}</tbody>
  </table></div>`;
}

function App({ st }) {
  return html`<div class="app"><${Transport} st=${st} /><${CueList} st=${st} /></div>`;
}

function draw(st) { render(html`<${App} st=${st} />`, document.getElementById("root")); }

function currentFlatCues(st) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  if (!list) return [];
  const out = [];
  const walk = (cues) => cues.forEach((c) => {
    out.push(c);
    if (c.group_mode !== "none" && !st.collapsed.has(c.id)) walk(c.children);
  });
  walk(list.cues);
  return out;
}

document.addEventListener("keydown", (e) => {
  if (e.repeat) return;
  if (e.code === "Space") { e.preventDefault(); postCmd("go"); }
  else if (e.code === "Escape") { postCmd("panic"); }
  else if (e.code === "ArrowDown" || e.code === "ArrowUp") {
    e.preventDefault();
    const st = store.getState();
    const flat = currentFlatCues(st);
    const cur = flat.findIndex((c) => c.id === st.playheads[st.activeListId]);
    const next = e.code === "ArrowDown" ? Math.min(cur + 1, flat.length - 1)
                                        : Math.max(cur - 1, 0);
    if (flat[next] && next !== cur) postCmd("select", { cue_id: flat[next].id });
  }
});

// Resync cycle (spec order): (1) SSE connected, (2) snapshot, (3) replay the
// events that arrived in between. Events between snapshot-compose (engine
// thread) and snapshot-apply are buffered so they are never clobbered.
let pendingEvents = null;   // non-null while a snapshot fetch is in flight

async function resync() {
  pendingEvents = [];
  try {
    const snap = await fetchSnapshot();
    store.applySnapshot(snap);
    for (const ev of pendingEvents) store.applyEvent(ev);   // spec step (3)
    store.setConnected(true);
  } catch (e) {
    console.error("snapshot failed", e);
  } finally {
    pendingEvents = null;
  }
}

function onEvent(ev) {
  if (ev.type === "show_loaded") { resync(); return; }
  if (pendingEvents) { pendingEvents.push(ev); return; }
  store.applyEvent(ev);
}

async function boot() {
  S = await loadStrings();
  store.subscribe(draw);
  draw(store.getState());
  connectEvents(
    onEvent,
    () => resync(),                       // onOpen: initial connect AND reconnect
    () => store.setConnected(false));     // onError: EventSource retries alone
}
boot();
```

- [ ] **Step 2: Verify against the dev server**

Run `python host/tools/dev_server.py`, open `http://127.0.0.1:8765/`. Expected:
transport bar (GO/PANIC/Pause/Open, show name "Dev Show"), table with 2 cues, playhead
row highlighted on cue 1, broken badge on cue 2, progress bar animating on cue 1 (fake
SSE), duration "4.0s" on cue 1. Click a row / press arrows / space: console of the dev
server prints the posted commands. Kill the dev server: "Reconnecting…" appears.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/app.js
git commit -m "feat(ui): execution UI - transport bar, live cue list, keyboard"
```

---

### Task 8: BridgeServer (Qt transport) + probe cache

**Files:**
- Create: `host/src/bridge_server.h`, `host/src/bridge_server.cpp`
- Modify: `host/src/real_obs_backend.h`, `host/src/real_obs_backend.cpp` (probe cache)
- Modify: `host/CMakeLists.txt` (plugin target ONLY: `src/bridge_server.cpp`; the .h has
  Q_OBJECT → AUTOMOC already ON)

**Interfaces:**
- Consumes: Tasks 1-5 (`HttpRequestBuffer`, `route_request`, `resolve_static`,
  `mime_for`, `inject_token`, `http_response`, `apply_command`, `open_show_on_engine`,
  `result_json`, `sse_frame`, `ProgressThrottle`, `snapshot_json`),
  `spectra::EngineThread::post`, `spectra::EventBus::subscribe`.
- Produces: `class BridgeServer : public QObject { public: BridgeServer(spectra::EngineThread&, spectra::EventBus&, QObject* parent = nullptr); ~BridgeServer(); bool start(); quint16 port() const; QString url() const; }`.
  Task 9 consumes it. No automated tests (Qt): covered by the smoke-test.

- [ ] **Step 1: Probe cache in RealObsBackend**

`host/src/real_obs_backend.h` — add to the private section:

```cpp
    std::map<std::string, std::optional<Ms>> probe_cache_;  // file -> duration; spec: snapshot must not re-probe
```

`host/src/real_obs_backend.cpp` — wrap `probe_duration`:

```cpp
std::optional<Ms> RealObsBackend::probe_duration(const std::string& file) {
    if (auto it = probe_cache_.find(file); it != probe_cache_.end()) return it->second;
    obs_data_t* settings = obs_data_create();
    obs_data_set_string(settings, "local_file", file.c_str());
    obs_source_t* tmp = obs_source_create_private("ffmpeg_source", "spectra_probe", settings);
    obs_data_release(settings);
    std::optional<Ms> result;
    if (tmp) {
        int64_t dur = obs_source_media_get_duration(tmp);
        obs_source_release(tmp);
        if (dur > 0) result = Ms{dur};
    }
    // Negative results are NOT cached: a probe can fail transiently before the
    // source backend is warm, and durations matter for the snapshot.
    if (result) probe_cache_[file] = result;
    return result;
}
```

- [ ] **Step 2: Write BridgeServer**

`host/src/bridge_server.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
// Core/host headers BEFORE Qt (Engine::emit vs Qt's emit macro; see plugin_main.cpp).
#include <spectra/engine_thread.h>
#include <spectra_host/bridge_events.h>
#include <spectra_host/bridge_http.h>

#include <cstdint>
#include <map>
#include <vector>

#include <nlohmann/json.hpp>

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

namespace spectra::host {

// Thin Qt transport for the bridge (spec: Capa de transporte). All protocol
// decisions live in bridge_* pure modules; this class only moves bytes and
// hops threads. Owned by the OBS main (Qt) thread.
//
// Lifetime contract: engine-posted lambdas capture `this`, so the object must
// outlive the EngineThread. Unload order: shutdown() -> engine teardown ->
// delete (queued invocations pending on a destroyed QObject are dropped by Qt).
class BridgeServer : public QObject {
    Q_OBJECT
public:
    BridgeServer(spectra::EngineThread& engine, spectra::EventBus& bus,
                 QObject* parent = nullptr);
    ~BridgeServer() override;   // calls shutdown()

    bool start();               // listen on 127.0.0.1, ephemeral port
    void shutdown();            // unsubscribe from the bus, close server + sockets; idempotent
    quint16 port() const { return server_ ? server_->serverPort() : 0; }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1/").arg(port()); }

private:
    void on_new_connection();
    void on_ready_read(QTcpSocket* sock);
    void handle(QTcpSocket* sock, const HttpRequest& req);
    void serve_static(QTcpSocket* sock, const HttpRequest& req);
    void begin_open_show(QPointer<QTcpSocket> sock, const nlohmann::json& body);
    void deliver_event(const spectra::Event& e);   // runs on the Qt thread

    spectra::EngineThread& engine_;
    spectra::EventBus& bus_;
    QTcpServer* server_{nullptr};
    std::string token_;
    std::map<QTcpSocket*, HttpRequestBuffer> buffers_;
    std::vector<QPointer<QTcpSocket>> sse_clients_;
    ProgressThrottle throttle_;
    std::uint64_t next_event_id_{0};
    std::uint64_t bus_subscription_{0};
};

}  // namespace spectra::host
```

`host/src/bridge_server.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "bridge_server.h"

#include <spectra_host/bridge_commands.h>
#include <spectra_host/bridge_routes.h>
#include <spectra_host/bridge_snapshot.h>

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>   // obs_log

#include <algorithm>

#include <QFileDialog>
#include <QFile>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QWidget>

namespace spectra::host {

namespace {
std::string random_token() {
    // QRandomGenerator::system() is cryptographically secure per Qt docs.
    std::string t;
    t.reserve(32);
    const char* hex = "0123456789abcdef";
    for (int i = 0; i < 32; ++i)
        t.push_back(hex[QRandomGenerator::system()->bounded(16)]);
    return t;
}
}  // namespace

BridgeServer::BridgeServer(spectra::EngineThread& engine, spectra::EventBus& bus,
                           QObject* parent)
    : QObject(parent), engine_(engine), bus_(bus), token_(random_token()) {}

BridgeServer::~BridgeServer() { shutdown(); }

void BridgeServer::shutdown() {
    if (bus_subscription_) { bus_.unsubscribe(bus_subscription_); bus_subscription_ = 0; }
    for (auto& c : sse_clients_)
        if (c) c->close();
    sse_clients_.clear();
    if (server_) server_->close();
}

bool BridgeServer::start() {
    server_ = new QTcpServer(this);
    QObject::connect(server_, &QTcpServer::newConnection, this,
                     &BridgeServer::on_new_connection);
    if (!server_->listen(QHostAddress::LocalHost, 0)) return false;

    // EventBus fires on the engine thread (events.h:61-64): hop to the Qt
    // thread before touching any socket. Queued invoke on `this` does that.
    bus_subscription_ = bus_.subscribe([this](const spectra::Event& e) {
        QMetaObject::invokeMethod(this, [this, e] { deliver_event(e); },
                                  Qt::QueuedConnection);
    });
    return true;
}

void BridgeServer::on_new_connection() {
    while (QTcpSocket* sock = server_->nextPendingConnection()) {
        buffers_.emplace(sock, HttpRequestBuffer{});
        QObject::connect(sock, &QTcpSocket::readyRead, this,
                         [this, sock] { on_ready_read(sock); });
        QObject::connect(sock, &QTcpSocket::disconnected, this, [this, sock] {
            buffers_.erase(sock);
            sock->deleteLater();
        });
    }
}

void BridgeServer::on_ready_read(QTcpSocket* sock) {
    auto it = buffers_.find(sock);
    if (it == buffers_.end()) return;
    QByteArray chunk = sock->readAll();
    auto st = it->second.feed(std::string_view(chunk.constData(),
                                               static_cast<std::size_t>(chunk.size())));
    using S = HttpRequestBuffer::Status;
    if (st == S::need_more) return;
    if (st == S::too_large || st == S::bad) {
        sock->write(QByteArray::fromStdString(
            http_response(400, "application/json", "{\"ok\":false,\"error\":\"bad request\"}")));
        sock->disconnectFromHost();
        return;
    }
    handle(sock, it->second.take());
}

void BridgeServer::handle(QTcpSocket* sock, const HttpRequest& req) {
    switch (route_request(req, token_)) {
    case Route::ui_static:
        serve_static(sock, req);
        return;
    case Route::forbidden:
        sock->write(QByteArray::fromStdString(
            http_response(403, "application/json", "{\"ok\":false,\"error\":\"forbidden\"}")));
        sock->disconnectFromHost();
        return;
    case Route::not_found:
        sock->write(QByteArray::fromStdString(
            http_response(404, "application/json", "{\"ok\":false,\"error\":\"not found\"}")));
        sock->disconnectFromHost();
        return;
    case Route::api_events: {
        sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                    "Cache-Control: no-cache\r\nConnection: keep-alive\r\n\r\n");
        sock->flush();
        buffers_.erase(sock);   // stream socket: no further requests parsed on it
        sse_clients_.push_back(sock);
        return;   // held open; cleaned up via disconnected/QPointer
    }
    case Route::api_snapshot: {
        QPointer<QTcpSocket> guard(sock);
        engine_.post([this, guard](spectra::Engine& e) {
            nlohmann::json snap = snapshot_json(e);   // engine thread
            QMetaObject::invokeMethod(this, [guard, snap = std::move(snap)] {
                if (!guard) return;                    // client left meanwhile
                guard->write(QByteArray::fromStdString(
                    http_response(200, "application/json", snap.dump())));
                guard->disconnectFromHost();
            }, Qt::QueuedConnection);
        });
        return;
    }
    case Route::api_cmd: {
        nlohmann::json body = nlohmann::json::parse(req.body, nullptr, false);
        if (body.is_discarded() || !body.is_object()) {
            sock->write(QByteArray::fromStdString(http_response(
                400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}")));
            sock->disconnectFromHost();
            return;
        }
        if (body.value("cmd", std::string()) == "open_show") {
            begin_open_show(QPointer<QTcpSocket>(sock), body);
            return;
        }
        QPointer<QTcpSocket> guard(sock);
        engine_.post([this, guard, body](spectra::Engine& e) {
            CommandResult r = apply_command(e, body);   // engine thread
            QMetaObject::invokeMethod(this, [guard, r] {
                if (!r.ok)   // spec: malformed/unknown -> {"ok":false} + log
                    obs_log(LOG_WARNING, "spectra: cmd failed: %s", r.error.c_str());
                if (!guard) return;
                guard->write(QByteArray::fromStdString(
                    http_response(200, "application/json", result_json(r).dump())));
                guard->disconnectFromHost();
            }, Qt::QueuedConnection);
        });
        return;
    }
    }
}

void BridgeServer::serve_static(QTcpSocket* sock, const HttpRequest& req) {
    char* ui_dir = obs_module_file("ui");
    std::filesystem::path root = ui_dir ? ui_dir : "";
    if (ui_dir) bfree(ui_dir);
    auto file = resolve_static(root, req.path);
    if (!file) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    QFile f(QString::fromStdString(file->string()));
    if (!f.open(QIODevice::ReadOnly)) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    std::string body = f.readAll().toStdString();
    if (file->filename() == "index.html") body = inject_token(std::move(body), token_);
    sock->write(QByteArray::fromStdString(http_response(200, mime_for(*file), body)));
    sock->disconnectFromHost();
}

void BridgeServer::begin_open_show(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    // Dialog on the Qt main thread (we are already on it), then load on the
    // engine thread, then answer back on the Qt thread (spec: cruce de hilos).
    std::string path = body.value("path", std::string());
    if (path.empty()) {
        QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
        QString sel = QFileDialog::getOpenFileName(main, "Open show", QString(),
                                                   "Spectra shows (*.spectra)");
        if (sel.isEmpty()) {
            if (sock)
                sock->write(QByteArray::fromStdString(http_response(
                    200, "application/json",
                    result_json({false, "cancelled"}).dump())));
            if (sock) sock->disconnectFromHost();
            return;
        }
        path = sel.toStdString();
    }
    engine_.post([this, sock, path](spectra::Engine& e) {
        CommandResult r = open_show_on_engine(e, path);
        QMetaObject::invokeMethod(this, [sock, r] {
            if (!sock) return;
            sock->write(QByteArray::fromStdString(
                http_response(200, "application/json", result_json(r).dump())));
            sock->disconnectFromHost();
        }, Qt::QueuedConnection);
    });
}

void BridgeServer::deliver_event(const spectra::Event& e) {
    if (!throttle_.allow(e)) return;
    if (sse_clients_.empty()) { ++next_event_id_; return; }  // no client: drop (spec)
    std::string frame = sse_frame(e, next_event_id_++);
    QByteArray bytes = QByteArray::fromStdString(frame);
    bool any_dead = false;
    for (auto& c : sse_clients_) {
        if (c && c->state() == QAbstractSocket::ConnectedState) {
            c->write(bytes);
            c->flush();
        } else {
            any_dead = true;
        }
    }
    if (any_dead)
        sse_clients_.erase(std::remove_if(sse_clients_.begin(), sse_clients_.end(),
                                          [](const QPointer<QTcpSocket>& c) {
                                              return !c || c->state() != QAbstractSocket::ConnectedState;
                                          }),
                           sse_clients_.end());
}

}  // namespace spectra::host
```

CMake — plugin target only, after `src/plugin_main.cpp`:

```cmake
        src/bridge_server.cpp
        src/bridge_server.h                         # Q_OBJECT: needs AUTOMOC
```

- [ ] **Step 3: Verify it compiles into the plugin**

Run (from repo root, absolute paths per state.md Build):
`cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: builds clean. Also rebuild + run the test suite (protocol sources unchanged
but CMake was touched): still green.

- [ ] **Step 4: Commit**

```bash
git add host/src/bridge_server.h host/src/bridge_server.cpp host/src/real_obs_backend.h host/src/real_obs_backend.cpp host/CMakeLists.txt
git commit -m "feat(host): Qt bridge transport (statics, commands, SSE) and probe cache"
```

---

### Task 9: plugin_main rewiring — harness out, bridge in

**Files:**
- Modify: `host/src/plugin_main.cpp`
- Delete: `host/data/panel.html`

**Interfaces:**
- Consumes: `BridgeServer` (Task 8).
- Produces: the shipping plugin entry. Kept: engine wiring, event logging, hotkeys
  (re-wired), CEF dock. Removed: port-42840 server, bundled-show auto-load, playhead
  wrap, `panel.html`.

- [ ] **Step 1: Rewrite plugin_main.cpp**

Changes, complete resulting content of the affected regions:

1. Includes: drop `<QUrl>`, `<QHostAddress>`, `<QTcpServer>`, `<QTcpSocket>`,
   `<spectra/show_io.h>`; add `#include "bridge_server.h"` (before Qt headers it is
   fine — it self-includes core first).
2. Globals: drop `g_http` and `g_paused`; add `spectra::host::BridgeServer* g_bridge = nullptr;`
3. Harness helpers become engine-command wrappers:

```cpp
// Frontend hotkeys (design §7). Pure engine commands; pause state is read on
// the engine thread (no plugin-side bool to desync from the UI's commands).
void hotkey_go() {
    if (g_engine) g_engine->post([](Engine& e) { e.go(); });
}
void hotkey_panic() {
    if (g_engine) g_engine->post([](Engine& e) { e.panic(); });
}
void hotkey_pause_toggle() {
    if (!g_engine) return;
    g_engine->post([](Engine& e) {
        if (e.snapshot().transport_paused) e.resume_all(); else e.pause_all();
    });
}
```

Hotkey callbacks call these (log lines stay, `"(hotkey)"` suffix; the pause callback
logs `"spectra: PAUSE toggle (hotkey)"` without the resolved state — the state is
visible in the `transport_paused/resumed` event log that follows).

4. Delete `start_test_http_server()` entirely.
5. In `obs_module_post_load`: delete the whole `obs_module_file("test-show.spectra")`
   auto-load block (cold start, spec) and the `start_test_http_server()` call. After the
   `EngineThread` creation add:

```cpp
    g_bridge = new spectra::host::BridgeServer(*g_engine, g_bus);
    if (g_bridge->start())
        obs_log(LOG_INFO, "spectra: bridge on %s", g_bridge->url().toUtf8().constData());
    else
        obs_log(LOG_ERROR, "spectra: bridge failed to start");
```

6. Dock creation: replace the `obs_module_file("panel.html")` block body with the
   bridge URL:

```cpp
    g_cef = obs_browser_init_panel();
    if (g_cef && g_bridge && g_bridge->port() != 0) {
        g_cef->init_browser();
        g_cef->wait_for_browser_init();
        QWidget* container = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(container);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(g_cef->create_widget(container, g_bridge->url().toStdString(), nullptr));
        obs_frontend_add_dock_by_id("spectra_dock", "Spectra", container);
    }
```

7. `obs_module_unload`: replace the `g_http` teardown with the bridge. Order matters
   (spec: shutdown order + the BridgeServer lifetime contract): first `shutdown()`
   closes sockets and unsubscribes from the bus, then the engine joins (a lambda mid-run
   that captured `this` still finds the object alive), and only then the object dies —
   Qt drops any queued invocations pending on a destroyed QObject:

```cpp
    if (g_bridge) g_bridge->shutdown();          // sockets + bus subscription down
    if (g_engine) g_engine.reset();              // join; in-flight posts see a live bridge
    if (g_bridge) { delete g_bridge; g_bridge = nullptr; }
    g_pool.reset();
```

(The posted-panic-on-unload is dropped: `EngineThread::stop` discards the queue, and
instance destructors already stop sources — noted in the session-11 review.)

8. Delete `host/data/panel.html` (`git rm host/data/panel.html`).

- [ ] **Step 2: Build plugin + tests**

`cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs` — clean.
Full test suite still green (`host\build\Debug\spectra-host-tests.exe`).

- [ ] **Step 3: Commit**

```bash
git add host/src/plugin_main.cpp
git rm host/data/panel.html
git commit -m "feat(host): plugin serves the real bridge and UI, smoke harness removed"
```

---

### Task 10: Smoke-test checklist + run in OBS

**Files:**
- Create: `docs/archive/smoke-test-bridge-ui.md`

**Interfaces:**
- Consumes: the installed plugin (Tasks 8-9).
- Produces: validated slice. Results recorded in the checklist file, per project
  convention (`docs/archive/smoke-test-audio.md`, `docs/archive/smoke-test-video-image.md`).

- [ ] **Step 1: Write the checklist**

`docs/archive/smoke-test-bridge-ui.md`:

```markdown
# Smoke test: bridge + execution UI (plan 3a)

Build and install per state.md -> Build -> "Plugin OBS (spectra-obs.dll)"; the whole
`host/data/` tree (now including `ui/`) goes under
`%ProgramData%\obs-studio\plugins\spectra-obs\data\`. OBS closed while copying.

- [ ] Plugin loads; log shows "spectra: bridge on http://127.0.0.1:<ephemeral port>/".
- [ ] The Spectra dock shows the UI: transport bar + "No show loaded" + Open.
- [ ] Open -> native dialog -> pick `data\test-show.spectra` -> 3 cues listed,
      durations non-empty (audio/video probed), playhead on cue 1.
- [ ] GO from the UI fires cue 1; row shows running state + progress bar.
- [ ] Space = GO, Escape = PANIC work with the dock focused.
- [ ] Pause button freezes; Resume continues; the button reflects state driven
      by `transport_paused/resumed` events (fire pause via hotkey too: no desync).
- [ ] PANIC stops all live rows.
- [ ] Click a row: playhead moves there (select). Arrow keys move it.
- [ ] Reload the dock (right-click -> refresh, or close/reopen) while a loop
      plays: audio keeps playing, UI reconnects and shows the running cue again.
- [ ] `curl http://127.0.0.1:<port>/api/snapshot` (no token) -> 403.
- [ ] `curl --path-as-is http://127.0.0.1:<port>/../test-show.spectra` -> 404
      (`--path-as-is` or curl normalizes the `..` away before sending).
- [ ] Hover a row: Preview/Stop buttons; Preview fires out of sequence (playhead
      does not move), Stop kills that cue only.
- [ ] Second snapshot (dock reload) logs no new `spectra_probe` source creations
      (probe cache) — check the OBS log.
- [ ] Hotkeys "Spectra: GO/PANIC/PAUSE toggle" still listed in OBS settings and work.
- [ ] OBS closes cleanly (no hang; bridge down before engine).

## Results

[PENDIENTE: run and record]
```

- [ ] **Step 2: Build, install, run the checklist in OBS**

Per state.md Build section. Close OBS; copy `spectra-obs.dll` + full `data/` tree;
launch OBS 32.1.1; walk every line; mark pass/fail; record results + the OBS log
filename in the Results section.

- [ ] **Step 3: Commit**

```bash
git add docs/archive/smoke-test-bridge-ui.md
git commit -m "test(host): bridge + UI smoke-test checklist and results"
```

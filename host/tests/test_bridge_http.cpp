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

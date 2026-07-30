// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/http_request.h>

#include <cctype>
#include <string>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("resolve joins base_url and path with exactly one slash") {
    HttpDestination d;
    d.base_url = "https://api.example.com/";
    http_request::HttpCall c;
    c.method = "GET";
    c.path = "/v1/x";
    CHECK(http_request::resolve(d, c).url == "https://api.example.com/v1/x");

    d.base_url = "https://api.example.com";
    c.path = "v1/x";
    CHECK(http_request::resolve(d, c).url == "https://api.example.com/v1/x");

    c.path = "";
    CHECK(http_request::resolve(d, c).url == "https://api.example.com");
}

TEST_CASE("resolve merges default headers with cue overrides case-insensitively") {
    HttpDestination d;
    d.headers = {{"Authorization", "Bearer d"}, {"Content-Type", "text/plain"}};
    http_request::HttpCall c;
    c.method = "POST";
    c.headers = {{"content-type", "application/json"}, {"X-Extra", "1"}};
    auto r = http_request::resolve(d, c);

    REQUIRE(r.headers.size() == 3);
    auto find = [&](const std::string& n) -> std::string {
        for (auto& h : r.headers) {
            std::string a = h.name, b = n;
            for (char& ch : a) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            for (char& ch : b) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (a == b) return h.value;
        }
        return "<none>";
    };
    CHECK(find("authorization") == "Bearer d");
    CHECK(find("content-type") == "application/json");
    CHECK(find("x-extra") == "1");
}

TEST_CASE("resolve passes method and body through") {
    HttpDestination d;
    d.base_url = "http://x";
    http_request::HttpCall c;
    c.method = "PUT";
    c.body = "{\"a\":1}";
    auto r = http_request::resolve(d, c);
    CHECK(r.method == "PUT");
    CHECK(r.body == "{\"a\":1}");
}

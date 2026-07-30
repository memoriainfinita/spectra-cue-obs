// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_http_sender.h"
#include <spectra_host/http_cue.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>

using namespace spectra::host;

static spectra::Cue http_cue(nlohmann::json params) {
    spectra::Cue c = spectra::Cue::make("1", "http");
    c.params = std::move(params);
    return c;
}

TEST_CASE("http cue-type identity and defaults", "[http]") {
    FakeHttpSender s;
    HttpCueType t(s);
    REQUIRE(t.id() == "http");
    REQUIRE(t.default_params()["method"] == "GET");
    REQUIRE(t.duration_of(http_cue({{"destination", "h1"}, {"method", "GET"}})) == spectra::Ms{0});
}

TEST_CASE("http cue validate is structural", "[http]") {
    FakeHttpSender s;
    HttpCueType t(s);
    REQUIRE(t.validate(http_cue({{"destination", "h1"}, {"method", "POST"}})));
    REQUIRE_FALSE(t.validate(http_cue({{"method", "POST"}})));                            // no destination
    REQUIRE_FALSE(t.validate(http_cue({{"destination", "h1"}, {"method", "FOO"}})));      // bad method
    REQUIRE_FALSE(t.validate(http_cue({{"destination", "h1"}, {"method", "GET"},
                                       {"headers", "notarray"}})));                       // headers not array
}

TEST_CASE("http cue start sends the resolved request with the cue id", "[http]") {
    FakeHttpSender s;
    s.set_destinations({{"h1", "One", "https://x", {{"Authorization", "Bearer d"}}}});
    HttpCueType t(s);
    spectra::Cue cue = http_cue({{"destination", "h1"}, {"method", "POST"},
                                 {"path", "/go"}, {"body", "hi"},
                                 {"headers", nlohmann::json::array({{{"name", "X"}, {"value", "1"}}})}});
    cue.id = "cue-7";

    bool finished = false;
    spectra::CueTypeCallbacks cb;
    cb.on_finished = [&] { finished = true; };
    auto inst = t.create_instance(cue, cb);
    REQUIRE(inst->start());

    REQUIRE(s.sent.size() == 1);
    CHECK(s.sent[0].cue_id == "cue-7");
    CHECK(s.sent[0].req.url == "https://x/go");
    CHECK(s.sent[0].req.method == "POST");
    CHECK(s.sent[0].req.body == "hi");
    CHECK(finished);
}

TEST_CASE("http cue start to an unknown destination reports error but still finishes", "[http]") {
    FakeHttpSender s;   // empty map
    HttpCueType t(s);
    std::string err;
    bool finished = false;
    spectra::CueTypeCallbacks cb;
    cb.on_error = [&](const std::string& m) { err = m; };
    cb.on_finished = [&] { finished = true; };
    auto inst = t.create_instance(http_cue({{"destination", "missing"}, {"method", "GET"}}), cb);
    REQUIRE(inst->start());
    CHECK(err.find("unknown destination") != std::string::npos);
    CHECK(finished);
}

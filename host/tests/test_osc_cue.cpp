// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_osc_sender.h"
#include <spectra_host/osc_cue.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>

using namespace spectra::host;

static spectra::Cue osc_cue(nlohmann::json params) {
    spectra::Cue c = spectra::Cue::make("1", "osc");
    c.params = std::move(params);
    return c;
}

TEST_CASE("osc cue-type identity and defaults", "[osc]") {
    FakeOscSender s;
    OscCueType t(s);
    REQUIRE(t.id() == "osc");
    REQUIRE(t.default_params()["address"] == "/");
    REQUIRE(t.duration_of(osc_cue({{"destination","d1"},{"address","/go"}})) == spectra::Ms{0});
}

TEST_CASE("osc cue validate is structural", "[osc]") {
    FakeOscSender s;
    OscCueType t(s);
    REQUIRE(t.validate(osc_cue({{"destination","d1"},{"address","/go"}})));
    REQUIRE(t.validate(osc_cue({{"destination","d1"},{"address","/go"},
                                {"args", nlohmann::json::array({{{"type","i"},{"value",1}}})}})));
    REQUIRE_FALSE(t.validate(osc_cue({{"address","/go"}})));                 // no destination
    REQUIRE_FALSE(t.validate(osc_cue({{"destination","d1"},{"address","go"}})));  // no leading /
    REQUIRE_FALSE(t.validate(osc_cue({{"destination","d1"},{"address","/go"},
                                {"args", nlohmann::json::array({{{"value",1}}})}})));  // arg has no type
}

TEST_CASE("osc cue start encodes and sends to the resolved destination", "[osc]") {
    FakeOscSender s;
    spectra::OscDestination d; d.id = "d1"; d.host = "10.0.0.9"; d.port = 9000;
    s.set_destinations({d});
    OscCueType t(s);

    bool finished = false;
    spectra::CueTypeCallbacks cb;
    cb.on_finished = [&]{ finished = true; };
    auto inst = t.create_instance(osc_cue({{"destination","d1"},{"address","/go"}}), cb);
    REQUIRE(inst->start());
    REQUIRE(finished);
    REQUIRE(s.sent.size() == 1);
    REQUIRE(s.sent[0]["dest"] == "d1");
    REQUIRE(s.sent[0]["host"] == "10.0.0.9");
    // "/go\0" + ",\0\0\0" = 8 bytes
    REQUIRE(s.sent[0]["bytes"].size() == 8);
}

TEST_CASE("osc cue start to an unknown destination reports error but still finishes", "[osc]") {
    FakeOscSender s;   // empty map
    OscCueType t(s);
    std::string err; bool finished = false;
    spectra::CueTypeCallbacks cb;
    cb.on_error = [&](const std::string& m){ err = m; };
    cb.on_finished = [&]{ finished = true; };
    auto inst = t.create_instance(osc_cue({{"destination","gone"},{"address","/go"}}), cb);
    REQUIRE(inst->start());
    REQUIRE_FALSE(err.empty());
    REQUIRE(finished);
}

TEST_CASE("osc cue: a message the system refuses to send is an error", "[osc]") {
    FakeOscSender s;
    spectra::OscDestination d; d.id = "d1"; d.host = "10.0.0.9"; d.port = 9000;
    s.set_destinations({d});
    s.fail = "10.0.0.9:9000 -> Host unreachable";
    OscCueType t(s);
    std::string err; bool finished = false;
    spectra::CueTypeCallbacks cb;
    cb.on_error = [&](const std::string& m){ err = m; };
    cb.on_finished = [&]{ finished = true; };
    auto inst = t.create_instance(osc_cue({{"destination","d1"},{"address","/go"}}), cb);
    REQUIRE(inst->start());
    REQUIRE(err == "osc: 10.0.0.9:9000 -> Host unreachable");
    REQUIRE(finished);
}

// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_midi_sender.h"
#include <spectra_host/midi_cue.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>

using namespace spectra;
using namespace spectra::host;

static Cue midi_cue(nlohmann::json params) {
    spectra::Cue c = spectra::Cue::make("1", "midi");   // factory, per test_osc_cue.cpp:11
    c.params = std::move(params);
    return c;
}

TEST_CASE("MidiCueType validate rejects bad params", "[midi_cue]") {
    FakeMidiSender snd;
    MidiCueType t{snd};
    REQUIRE_FALSE(t.validate(midi_cue({})));                                  // no destination
    REQUIRE_FALSE(t.validate(midi_cue({{"destination","m1"},
        {"messages", {{{"type","bogus"},{"channel",1},{"number",1},{"value",1}}}}})));
    REQUIRE(t.validate(midi_cue({{"destination","m1"},
        {"messages", {{{"type","note_on"},{"channel",1},{"number",60},{"value",100}}}}})));
}

TEST_CASE("MidiCueType start encodes each message and sends to the destination", "[midi_cue]") {
    FakeMidiSender snd;
    snd.set_destinations({{"m1", "Pad", "Port A"}});
    MidiCueType t{snd};
    Cue c = midi_cue({{"destination","m1"},
        {"messages", {
            {{"type","note_on"},{"channel",1},{"number",60},{"value",100}},
            {{"type","cc"},{"channel",1},{"number",7},{"value",64}}}}});
    bool finished = false;
    CueTypeCallbacks cb; cb.on_finished = [&] { finished = true; };
    auto inst = t.create_instance(c, cb);
    REQUIRE(inst->start());
    REQUIRE(finished);
    REQUIRE(snd.sent.size() == 2);
    REQUIRE(snd.sent[0]["dest"] == "m1");
    REQUIRE(snd.sent[0]["bytes"][0] == 0x90);
    REQUIRE(snd.sent[1]["bytes"][0] == 0xB0);
}

TEST_CASE("MidiCueType reports an error for an unknown destination", "[midi_cue]") {
    FakeMidiSender snd;   // no destinations registered
    MidiCueType t{snd};
    std::string err;
    CueTypeCallbacks cb; cb.on_error = [&](const std::string& e) { err = e; };
    auto inst = t.create_instance(midi_cue({{"destination","zz"},
        {"messages", {{{"type","note_on"},{"channel",1},{"number",1},{"value",1}}}}}), cb);
    inst->start();
    REQUIRE(err == "midi: destination 'zz' is missing or its port is not connected");
}

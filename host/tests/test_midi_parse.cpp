// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/midi_parse.h>
#include <spectra_host/osc_message.h>

using namespace spectra::host;

TEST_CASE("note-on parses to midi_note with velocity as value", "[trigger][midi]") {
    auto m = parse_midi({0x91, 60, 100});   // channel 2, note 60, vel 100
    REQUIRE(m.has_value());
    REQUIRE(m->source.kind == "midi_note");
    REQUIRE(m->source.channel == 2);
    REQUIRE(m->source.number == 60);
    REQUIRE(m->value == 100);
}

TEST_CASE("note-on with velocity 0 is a note-off and yields nothing", "[trigger][midi]") {
    REQUIRE_FALSE(parse_midi({0x90, 60, 0}).has_value());
}

TEST_CASE("note-off status yields nothing", "[trigger][midi]") {
    REQUIRE_FALSE(parse_midi({0x80, 60, 64}).has_value());
}

TEST_CASE("control change parses to midi_cc with value", "[trigger][midi]") {
    auto m = parse_midi({0xB0, 7, 127});    // channel 1, cc 7, value 127
    REQUIRE(m.has_value());
    REQUIRE(m->source.kind == "midi_cc");
    REQUIRE(m->source.channel == 1);
    REQUIRE(m->source.number == 7);
    REQUIRE(m->value == 127);
}

TEST_CASE("program change parses to midi_pc", "[trigger][midi]") {
    auto m = parse_midi({0xC3, 5});         // channel 4, program 5
    REQUIRE(m.has_value());
    REQUIRE(m->source.kind == "midi_pc");
    REQUIRE(m->source.channel == 4);
    REQUIRE(m->source.number == 5);
}

TEST_CASE("short or unknown midi yields nothing", "[trigger][midi]") {
    REQUIRE_FALSE(parse_midi({0x90, 60}).has_value());   // missing velocity
    REQUIRE_FALSE(parse_midi({0xF0}).has_value());       // sysex, unsupported
    REQUIRE_FALSE(parse_midi({}).has_value());
}

TEST_CASE("osc decode_address reads the padded address string", "[trigger][osc]") {
    const unsigned char raw[] = {'/','g','o',0, ',',0,0,0};
    std::vector<std::byte> d;
    for (unsigned char c : raw) d.push_back(std::byte{c});
    auto a = osc_message::decode_address(d);
    REQUIRE(a.has_value());
    REQUIRE(*a == "/go");
}

TEST_CASE("osc decode_address rejects a datagram not starting with slash", "[trigger][osc]") {
    const unsigned char raw[] = {'x', 0, 0, 0};
    std::vector<std::byte> d;
    for (unsigned char c : raw) d.push_back(std::byte{c});
    REQUIRE_FALSE(osc_message::decode_address(d).has_value());
}

TEST_CASE("sysex never reaches the trigger path so the raw tap can let it through") {
    // The input stops ignoring sysex in this phase (a plugin needs it). This is
    // the assumption that makes that safe: the trigger parser has no branch for
    // 0xF0 and returns nothing, so nothing new can dispatch a cue.
    REQUIRE_FALSE(parse_midi({0xF0, 0x7E, 0x00, 0x06, 0x01, 0xF7}).has_value());
    REQUIRE_FALSE(parse_midi({0xF7}).has_value());
    REQUIRE_FALSE(parse_midi({0xF8}).has_value());   // timing clock, still ignored by RtMidi
}

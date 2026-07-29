// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/midi_message.h>

using namespace spectra::host;

static std::vector<int> bytes(const MidiMsg& m) {
    std::vector<int> out;
    for (std::byte b : midi_message::encode(m))
        out.push_back(static_cast<int>(static_cast<unsigned char>(b)));
    return out;
}

TEST_CASE("encode note_on: status|ch, note, velocity", "[midi_msg]") {
    REQUIRE(bytes({"note_on", 1, 60, 100}) == std::vector<int>{0x90, 60, 100});
    REQUIRE(bytes({"note_on", 16, 60, 100}) == std::vector<int>{0x9F, 60, 100});
}
TEST_CASE("encode note_off uses 0x80 and velocity 0", "[midi_msg]") {
    REQUIRE(bytes({"note_off", 1, 60, 100}) == std::vector<int>{0x80, 60, 0});
}
TEST_CASE("encode cc: 0xB0|ch, number, value", "[midi_msg]") {
    REQUIRE(bytes({"cc", 2, 7, 127}) == std::vector<int>{0xB1, 7, 127});
}
TEST_CASE("encode program_change: 0xC0|ch, number (2 bytes)", "[midi_msg]") {
    REQUIRE(bytes({"program_change", 1, 5, 99}) == std::vector<int>{0xC0, 5});
}
TEST_CASE("encode clamps data to 0..127 and unknown type is empty", "[midi_msg]") {
    REQUIRE(bytes({"note_on", 1, 200, 200}) == std::vector<int>{0x90, 127, 127});
    REQUIRE(bytes({"bogus", 1, 1, 1}).empty());
}

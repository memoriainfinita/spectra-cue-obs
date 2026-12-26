// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "midi_port_match.h"

using Ports = std::vector<std::string>;

// Said out loud, so both spellings are tested on every platform.
static auto match_midi_port(const Ports& ports, const std::string& wanted) {
    return spectra::host::match_midi_port(ports, wanted, true);
}
static auto match_plain(const Ports& ports, const std::string& wanted) {
    return spectra::host::match_midi_port(ports, wanted, false);
}

TEST_CASE("midi port: the exact spelling wins") {
    REQUIRE(match_midi_port(Ports{"Synth 0", "Pad 1", "Pad 2"}, "Pad 2") == 2u);
}

TEST_CASE("midi port: the name Windows shows is enough") {
    REQUIRE(match_midi_port(Ports{"Synth 0", "loopMIDI Port 1"}, "loopMIDI Port") == 1u);
}

TEST_CASE("midi port: a stored position that moved still finds its device") {
    REQUIRE(match_midi_port(Ports{"Synth 0", "Other 1", "Pad 2"}, "Pad 1") == 2u);
}

TEST_CASE("midi port: a device whose own name ends in a number") {
    REQUIRE(match_midi_port(Ports{"Deck 1 0", "Deck 2 1"}, "Deck 2") == 1u);
}

TEST_CASE("midi port: two devices with one name are not guessed between") {
    REQUIRE_FALSE(match_midi_port(Ports{"Pad 1", "Pad 2"}, "Pad"));
    REQUIRE_FALSE(match_midi_port(Ports{"Pad 1", "Pad 2"}, "Pad 7"));
}

TEST_CASE("midi port: absent, empty and all-digit names") {
    REQUIRE_FALSE(match_midi_port(Ports{"Synth 0"}, "Pad"));
    REQUIRE_FALSE(match_midi_port(Ports{" 0", "0"}, ""));
    REQUIRE_FALSE(match_midi_port(Ports{}, "Pad"));
}

TEST_CASE("midi port, names without a position: a final number is the device's own") {
    const Ports buses{"IAC Driver Bus 1", "IAC Driver Bus 2"};
    REQUIRE(match_plain(buses, "IAC Driver Bus 2") == 1u);
    REQUIRE_FALSE(match_plain(Ports{"IAC Driver Bus 2"}, "IAC Driver Bus 1"));
    REQUIRE_FALSE(match_plain(Ports{"IAC Driver Bus 2"}, "IAC Driver Bus"));
}

TEST_CASE("midi port, names without a position: two with one name are not guessed between") {
    REQUIRE_FALSE(match_plain(Ports{"Pad", "Pad"}, "Pad"));
    REQUIRE_FALSE(match_plain(Ports{"Pad"}, ""));
}

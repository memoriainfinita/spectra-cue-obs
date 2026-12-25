// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "midi_port_match.h"

using spectra::host::match_midi_port;
using Ports = std::vector<std::string>;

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

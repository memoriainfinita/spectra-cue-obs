// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>
#include <spectra/commands.h>

using namespace spectra;

TEST_CASE("find_midi_destination returns the matching destination or null", "[midi_dest]") {
    Show s;
    s.midi_destinations.push_back({"m1", "Launchpad", "Launchpad MK2"});
    REQUIRE(s.find_midi_destination("m1") != nullptr);
    REQUIRE(s.find_midi_destination("m1")->port_name == "Launchpad MK2");
    REQUIRE(s.find_midi_destination("nope") == nullptr);
}

TEST_CASE("midi_destinations round-trip through show_io", "[midi_dest]") {
    Show s;
    s.midi_destinations.push_back({"m1", "Launchpad", "Launchpad MK2"});
    ShowParseResult r = show_from_json(show_to_json(s));   // show_io.h entry points
    REQUIRE(r.ok);
    REQUIRE(r.show.midi_destinations.size() == 1);
    REQUIRE(r.show.midi_destinations[0].id == "m1");
    REQUIRE(r.show.midi_destinations[0].name == "Launchpad");
    REQUIRE(r.show.midi_destinations[0].port_name == "Launchpad MK2");
}

TEST_CASE("Add/Edit/Remove MidiDestinationCommand with undo", "[midi_dest][cmd]") {
    Show s;
    UndoStack stack;

    stack.execute(std::make_unique<AddMidiDestinationCommand>(
        MidiDestination{"m1", "Pad", "Port A"}), s);
    REQUIRE(s.midi_destinations.size() == 1);

    MidiDestination before = *s.find_midi_destination("m1");
    MidiDestination after = before; after.port_name = "Port B";
    stack.execute(std::make_unique<EditMidiDestinationCommand>(before, after), s);
    REQUIRE(s.find_midi_destination("m1")->port_name == "Port B");
    stack.undo(s);
    REQUIRE(s.find_midi_destination("m1")->port_name == "Port A");

    stack.execute(std::make_unique<RemoveMidiDestinationCommand>("m1"), s);
    REQUIRE(s.find_midi_destination("m1") == nullptr);
    stack.undo(s);
    REQUIRE(s.find_midi_destination("m1") != nullptr);   // re-inserted at same index
}

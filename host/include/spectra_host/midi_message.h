// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace spectra::host {

// One outbound MIDI message. `type`: "note_on" / "note_off" / "cc" /
// "program_change". channel 1..16; number/value 0..127 (clamped on encode).
struct MidiMsg {
    std::string type;
    int channel{1};
    int number{0};
    int value{0};
};

namespace midi_message {
// Encode to raw MIDI bytes. note_on/note_off/cc are 3 bytes, program_change 2.
// note_off forces velocity 0; program_change ignores value. Unknown type -> empty.
std::vector<std::byte> encode(const MidiMsg& m);
}  // namespace midi_message

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_message.h>

#include <algorithm>

namespace spectra::host::midi_message {

namespace {
std::byte b(int v) { return std::byte{static_cast<unsigned char>(v & 0xFF)}; }
int clamp7(int v) { return std::clamp(v, 0, 127); }
int status(int high_nibble, int channel) {
    int ch = std::clamp(channel, 1, 16) - 1;   // 1..16 -> 0..15
    return high_nibble | ch;
}
}  // namespace

std::vector<std::byte> encode(const MidiMsg& m) {
    std::vector<std::byte> out;
    if (m.type == "note_on") {
        out = {b(status(0x90, m.channel)), b(clamp7(m.number)), b(clamp7(m.value))};
    } else if (m.type == "note_off") {
        out = {b(status(0x80, m.channel)), b(clamp7(m.number)), b(0)};
    } else if (m.type == "cc") {
        out = {b(status(0xB0, m.channel)), b(clamp7(m.number)), b(clamp7(m.value))};
    } else if (m.type == "program_change") {
        out = {b(status(0xC0, m.channel)), b(clamp7(m.number))};
    }
    return out;   // unknown type -> empty
}

}  // namespace spectra::host::midi_message

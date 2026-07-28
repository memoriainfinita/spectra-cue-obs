// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_parse.h>

namespace spectra::host {

std::optional<InboundMessage> parse_midi(const std::vector<unsigned char>& bytes) {
    if (bytes.empty()) return std::nullopt;
    const unsigned char status = bytes[0];
    const int channel = (status & 0x0F) + 1;   // 1..16
    const unsigned char hi = status & 0xF0;

    InboundMessage m;
    m.from_loopback = true;   // physical device

    if (hi == 0x90) {                          // note-on
        if (bytes.size() < 3) return std::nullopt;
        if (bytes[2] == 0) return std::nullopt; // velocity 0 == note-off
        m.source = spectra::TriggerSource{"midi_note", channel, bytes[1], ""};
        m.value = bytes[2];
        return m;
    }
    if (hi == 0x80) return std::nullopt;       // note-off
    if (hi == 0xB0) {                          // control change
        if (bytes.size() < 3) return std::nullopt;
        m.source = spectra::TriggerSource{"midi_cc", channel, bytes[1], ""};
        m.value = bytes[2];
        return m;
    }
    if (hi == 0xC0) {                          // program change
        if (bytes.size() < 2) return std::nullopt;
        m.source = spectra::TriggerSource{"midi_pc", channel, bytes[1], ""};
        return m;
    }
    return std::nullopt;                        // everything else unsupported
}

}  // namespace spectra::host

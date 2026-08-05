// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include <spectra_host/inbound_message.h>

namespace spectra::host {

// The only real-world seam for control input. The real impl opens QUdpSocket +
// RtMidi and calls the handler on the Qt / RtMidi thread; the fake injects.
class TriggerInput {
public:
    virtual ~TriggerInput() = default;
    using Handler = std::function<void(const InboundMessage&)>;
    virtual void set_handler(Handler handler) = 0;
    // Raw bytes as they arrive from a MIDI input, before any parsing, with the
    // port they came from. Set by the plugin system; the trigger path above is
    // unaffected. Called on the RtMidi thread: whatever is installed here does
    // its own hop.
    using RawMidiTap =
        std::function<void(const std::string& port, const std::vector<std::byte>& bytes)>;
    virtual void set_raw_midi_tap(RawMidiTap tap) = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
};

}  // namespace spectra::host

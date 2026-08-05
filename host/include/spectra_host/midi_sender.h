// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include <spectra/show.h>   // MidiDestination

namespace spectra::host {

// The only MIDI-output seam. Owns the live destination map (synced from the
// show) and sends raw MIDI bytes. Real impl uses RtMidiOut; the fake records.
// All calls happen on the engine thread (single-threaded).
class MidiSender {
public:
    virtual ~MidiSender() = default;
    virtual void set_destinations(const std::vector<spectra::MidiDestination>& dests) = 0;
    // Resolve dest_id -> port and send. false if the id is unknown or the port is closed.
    virtual bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) = 0;
    // Send to a port by name, with no show destination in between. A plugin's
    // MIDI is its own: routing it through a named destination would make the
    // plugin depend on show configuration it did not write. false if the port
    // cannot be opened. Engine thread, like send().
    virtual bool send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) = 0;
};

}  // namespace spectra::host

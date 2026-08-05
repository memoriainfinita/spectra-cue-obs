// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: includes RtMidi (never in the test target).
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <RtMidi.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// Sends raw MIDI over RtMidiOut. All calls come from the engine thread. Holds one
// open RtMidiOut per destination whose port_name matches an enumerated port.
// rescan() re-resolves after hotplug (mold: RealTriggerInput's input rescan).
class RealMidiSender : public MidiSender {
public:
    void set_destinations(const std::vector<spectra::MidiDestination>& dests) override;
    bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) override;
    bool send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) override;
    bool rescan();   // reopen if the port count changed; true if it did

private:
    void resolve();  // (re)open each destination's port by name
    static bool write_bytes(RtMidiOut& out, const std::vector<std::byte>& bytes);
    struct Out {
        std::string port_name;
        std::unique_ptr<RtMidiOut> out;   // null if the port is not present
    };
    std::vector<spectra::MidiDestination> dests_;
    std::map<std::string, Out> map_;   // dest_id -> open port
    // Ports opened by name for plugins, with no destination behind them.
    std::map<std::string, std::unique_ptr<RtMidiOut>> raw_;
    unsigned int ports_seen_{static_cast<unsigned int>(-1)};
};

}  // namespace spectra::host

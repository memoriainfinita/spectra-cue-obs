// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: includes RtMidi (never in the test target).
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <RtMidi.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// Sends raw MIDI over RtMidiOut. Everything comes from the engine thread but
// rescan(), which the Qt main thread calls on a timer: mx_ keeps it from closing
// a port the engine is sending through. Holds one open RtMidiOut per destination whose port_name matches an enumerated port.
// rescan() re-resolves after hotplug (mold: RealTriggerInput's input rescan).
class RealMidiSender : public MidiSender {
public:
    void set_destinations(const std::vector<spectra::MidiDestination>& dests) override;
    bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) override;
    bool send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) override;
    bool rescan();   // reopen if the devices changed; true if they did

private:
    void resolve();  // (re)open each destination's port by name; under mx_
    static bool write_bytes(RtMidiOut& out, const std::vector<std::byte>& bytes);
    struct Out {
        std::string port_name;
        std::unique_ptr<RtMidiOut> out;   // null if the port is not present
    };
    std::mutex mx_;
    std::vector<spectra::MidiDestination> dests_;
    std::map<std::string, Out> map_;   // dest_id -> open port
    // Ports opened by name for plugins, with no destination behind them.
    std::map<std::string, std::unique_ptr<RtMidiOut>> raw_;
    unsigned int ports_seen_{static_cast<unsigned int>(-1)};
    unsigned int changes_seen_{0};
};

}  // namespace spectra::host

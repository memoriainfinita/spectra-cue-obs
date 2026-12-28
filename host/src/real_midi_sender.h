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
// a port the engine is sending through. Holds one open RtMidiOut per destination
// whose port_name matches an enumerated port. rescan() re-resolves after hotplug
// (mold: RealTriggerInput's input rescan).
class RealMidiSender : public MidiSender {
public:
    void set_destinations(const std::vector<spectra::MidiDestination>& dests) override;
    bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) override;
    bool send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) override;
    // Reopens if the devices changed, and otherwise tries again the ports that did
    // not open, such as one another program had. True if anything was opened anew.
    bool rescan();

private:
    void resolve(RtMidiOut& probe);       // close all and open them again; under mx_
    bool open_missing(RtMidiOut& probe);  // the destinations with no port yet; true if any opened; under mx_
    static bool write_bytes(RtMidiOut& out, const std::vector<std::byte>& bytes);
    struct Out {
        std::string port_name;
        unsigned int port{0};             // its index, while out is set
        // Null if the port is not present or did not open. Shared by the
        // destinations that name one port: Windows opens it once per program.
        std::shared_ptr<RtMidiOut> out;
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

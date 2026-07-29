// SPDX-License-Identifier: GPL-3.0
#include "real_midi_sender.h"

namespace spectra::host {

void RealMidiSender::set_destinations(const std::vector<spectra::MidiDestination>& dests) {
    dests_ = dests;
    resolve();
}

void RealMidiSender::resolve() {
    map_.clear();
    try {
        RtMidiOut probe;
        unsigned int n = probe.getPortCount();
        ports_seen_ = n;
        for (const auto& d : dests_) {
            Out o; o.port_name = d.port_name;
            for (unsigned int i = 0; i < n; ++i) {
                if (probe.getPortName(i) == d.port_name) {
                    o.out = std::make_unique<RtMidiOut>();
                    o.out->openPort(i);
                    break;
                }
            }
            map_[d.id] = std::move(o);
        }
    } catch (const RtMidiError&) {
        // Enumeration failed; leave map_ empty, retry on next rescan.
    }
}

bool RealMidiSender::rescan() {
    try {
        RtMidiOut probe;
        unsigned int n = probe.getPortCount();
        if (n == ports_seen_) return false;
        resolve();   // sets ports_seen_ = n
        return true;
    } catch (const RtMidiError&) {
        return false;
    }
}

bool RealMidiSender::send(const std::string& dest_id, const std::vector<std::byte>& bytes) {
    auto it = map_.find(dest_id);
    if (it == map_.end() || !it->second.out) return false;
    std::vector<unsigned char> msg;
    msg.reserve(bytes.size());
    for (std::byte b : bytes) msg.push_back(static_cast<unsigned char>(b));
    try {
        it->second.out->sendMessage(&msg);
    } catch (const RtMidiError&) {
        return false;
    }
    return true;
}

}  // namespace spectra::host

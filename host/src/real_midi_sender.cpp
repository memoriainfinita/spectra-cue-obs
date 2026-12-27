// SPDX-License-Identifier: GPL-3.0
#include "real_midi_sender.h"
#include "midi_port_match.h"
#include "midi_setup.h"

namespace spectra::host {

namespace {

std::optional<unsigned int> find_port(RtMidiOut& out, const std::string& wanted) {
    std::vector<std::string> names;
    const unsigned int n = out.getPortCount();
    for (unsigned int i = 0; i < n; ++i) names.push_back(out.getPortName(i));
    return match_midi_port(names, wanted);
}

}  // namespace

void RealMidiSender::set_destinations(const std::vector<spectra::MidiDestination>& dests) {
    std::lock_guard<std::mutex> lock(mx_);
    dests_ = dests;
    try {
        RtMidiOut probe;
        resolve(probe);
    } catch (const RtMidiError&) {
        // Enumeration failed: no port is open, and a rescan tries again.
        map_.clear();
        raw_.clear();
        ports_seen_ = static_cast<unsigned int>(-1);
    }
}

void RealMidiSender::resolve(RtMidiOut& probe) {
    map_.clear();
    // Ports opened for plugins go too: after a hotplug the indices moved, so an
    // open handle may point at a device that is no longer the one asked for.
    raw_.clear();
    ports_seen_ = probe.getPortCount();
    for (const auto& d : dests_) map_[d.id].port_name = d.port_name;
    open_missing(probe);
}

bool RealMidiSender::open_missing(RtMidiOut& probe) {
    bool opened = false;
    for (auto& [id, o] : map_) {
        if (o.out) continue;
        // Each on its own: a port that does not open leaves the others alone.
        try {
            const auto port = find_port(probe, o.port_name);
            if (!port) continue;
            for (const auto& [other_id, other] : map_)
                if (other.out && other.port == *port) o.out = other.out;
            if (!o.out) {
                auto out = std::make_shared<RtMidiOut>();
                out->openPort(*port);
                o.out = std::move(out);
            }
            o.port = *port;
            opened = true;
        } catch (const RtMidiError&) {
            // Taken by another program, or gone since it was listed.
        }
    }
    return opened;
}

bool RealMidiSender::rescan() {
    const unsigned int changes = midi_setup_changes();
    try {
        RtMidiOut probe;
        unsigned int n = probe.getPortCount();
        std::lock_guard<std::mutex> lock(mx_);
        if (n == ports_seen_ && changes == changes_seen_) return open_missing(probe);
        changes_seen_ = changes;
        resolve(probe);   // sets ports_seen_
        return true;
    } catch (const RtMidiError&) {
        return false;
    }
}

bool RealMidiSender::write_bytes(RtMidiOut& out, const std::vector<std::byte>& bytes) {
    std::vector<unsigned char> msg;
    msg.reserve(bytes.size());
    for (std::byte b : bytes) msg.push_back(static_cast<unsigned char>(b));
    try {
        out.sendMessage(&msg);
    } catch (const RtMidiError&) {
        return false;
    }
    return true;
}

bool RealMidiSender::send(const std::string& dest_id, const std::vector<std::byte>& bytes) {
    std::lock_guard<std::mutex> lock(mx_);
    auto it = map_.find(dest_id);
    if (it == map_.end() || !it->second.out) return false;
    return write_bytes(*it->second.out, bytes);
}

bool RealMidiSender::send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) {
    std::lock_guard<std::mutex> lock(mx_);
    // Reuse a port a destination already opened when the name matches: two
    // RtMidiOut on one port is two handles to the same device for no reason.
    for (auto& entry : map_)
        if (entry.second.port_name == port_name && entry.second.out)
            return write_bytes(*entry.second.out, bytes);

    auto it = raw_.find(port_name);
    if (it == raw_.end()) {
        // A plugin must not need a show destination to exist before it can talk
        // to a device, so an unknown name opens a private port here.
        try {
            auto out = std::make_unique<RtMidiOut>();
            if (const auto port = find_port(*out, port_name)) {
                out->openPort(*port);
                it = raw_.emplace(port_name, std::move(out)).first;
            }
        } catch (const RtMidiError&) {
            return false;
        }
        if (it == raw_.end()) return false;   // no such port
    }
    return write_bytes(*it->second, bytes);
}

}  // namespace spectra::host

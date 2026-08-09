// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_capability.h>

#include <algorithm>

namespace spectra::host {

namespace {
// 0..255 only. A value outside that is a bug in the plugin, and truncating it
// would put a byte on the wire that nobody wrote.
bool byte_array(const nlohmann::json& a, std::vector<std::byte>& out) {
    if (!a.contains("bytes") || !a["bytes"].is_array()) return false;
    for (const auto& v : a["bytes"]) {
        if (!v.is_number_integer()) return false;
        const long long n = v.get<long long>();
        if (n < 0 || n > 255) return false;
        out.push_back(static_cast<std::byte>(n));
    }
    return !out.empty();
}
}  // namespace

CapabilityResult MidiCapability::call(const CapabilityCall& c) {
    if (c.method == "ports")
        return CapabilityResult::good(
            nlohmann::json{{"ports", ports_ ? ports_() : std::vector<std::string>{}}});

    if (c.method == "send") {
        if (!c.args.contains("port") || !c.args["port"].is_string())
            return CapabilityResult::bad(kErrBadArgs);
        std::vector<std::byte> bytes;
        if (!byte_array(c.args, bytes)) return CapabilityResult::bad(kErrBadArgs);
        if (!sender_ || !post_) return CapabilityResult::bad("no_midi");
        const std::string port = c.args["port"].get<std::string>();
        // Answered here rather than left to send_raw, which runs on the engine
        // thread with the reply already written: a name the machine does not
        // have would come back ok and emit nothing. The enumeration is the same
        // one `ports` serves, so a plugin can only fail this by not looking.
        // Output spellings only -- an input port ("loopMIDI Port 0") is not
        // somewhere bytes can be sent, and naming it is the mistake this catches.
        if (ports_) {
            const std::vector<std::string> known = ports_();
            if (std::find(known.begin(), known.end(), port) == known.end())
                return CapabilityResult::bad(kErrNotFound);
        }
        MidiSender* sender = sender_;
        post_([sender, port, bytes] { sender->send_raw(port, bytes); });
        return CapabilityResult::good();
    }

    if (c.method == "listen") {
        if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
        std::string port;
        if (c.args.contains("port")) {
            if (!c.args["port"].is_string()) return CapabilityResult::bad(kErrBadArgs);
            port = c.args["port"].get<std::string>();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& l : listeners_)
            if (l.client == c.client && l.plugin == c.plugin && l.ref == c.ref)
                return CapabilityResult::good();   // a retry is not a second listener
        listeners_.push_back(Listener{c.client, c.plugin, c.ref, port});
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

void MidiCapability::on_raw_midi(const std::string& port, const std::vector<std::byte>& bytes) {
    nlohmann::json jb = nlohmann::json::array();
    for (std::byte b : bytes) jb.push_back(static_cast<int>(static_cast<unsigned char>(b)));
    std::vector<Listener> targets;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& l : listeners_)
            if (l.port.empty() || l.port == port) targets.push_back(l);
    }
    // Sent outside the lock: the sink ends in a queued invoke to another thread,
    // and holding a mutex across that is how a two-panel deadlock is built.
    if (!sink_) return;
    for (const auto& l : targets)
        sink_(l.client, nlohmann::json{{"type", "plugin_event"},
                                       {"plugin", l.plugin},
                                       {"capability", "midi"},
                                       {"ref", l.ref},
                                       {"payload", {{"port", port}, {"bytes", jb}}}});
}

void MidiCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const Listener& l) {
                                        return (client.empty() || l.client == client) &&
                                               (plugin.empty() || l.plugin == plugin);
                                    }),
                     listeners_.end());
}

void MidiCapability::close_ref(const std::string& client, const std::string& plugin,
                               const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const Listener& l) {
                                        return l.client == client && l.plugin == plugin &&
                                               l.ref == ref;
                                    }),
                     listeners_.end());
}

}  // namespace spectra::host

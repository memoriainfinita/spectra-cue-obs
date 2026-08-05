// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_capability.h>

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
        MidiSender* sender = sender_;
        post_([sender, port, bytes] { sender->send_raw(port, bytes); });
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

}  // namespace spectra::host

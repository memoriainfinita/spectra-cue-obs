// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// The RPC envelope a panel sends: one command for every capability, so adding
// one never touches the long if-chain in bridge_commands.
struct CapabilityCall {
    std::string client;      // the open panel, from its SSE query
    std::string plugin;      // plugin id
    std::string capability;  // registered name
    std::string method;
    std::string ref;         // panel-minted handle; empty for one-shot calls
    nlohmann::json args = nlohmann::json::object();
};

struct CapabilityResult {
    bool ok{false};
    nlohmann::json result;   // null unless the method returns something
    std::string error;       // set when !ok

    static CapabilityResult good(nlohmann::json v = nlohmann::json()) {
        return CapabilityResult{true, std::move(v), {}};
    }
    static CapabilityResult bad(std::string e) {
        return CapabilityResult{false, nlohmann::json(), std::move(e)};
    }
};

inline constexpr const char* kErrUnknownCapability = "unknown_capability";
inline constexpr const char* kErrUnknownMethod = "unknown_method";
inline constexpr const char* kErrBadCall = "bad_call";
inline constexpr const char* kErrBadArgs = "bad_args";

// Shared failure modes of the machine-level capabilities. A plugin reacts
// differently to "the port is taken" than to "the path is not there", so the
// spelling is decided once here instead of per capability.
inline constexpr const char* kErrBusy = "busy";            // exclusive resource already owned
inline constexpr const char* kErrNotFound = "not_found";   // path, port or ref does not exist
inline constexpr const char* kErrDenied = "denied";        // the OS refused
inline constexpr const char* kErrTimeout = "timeout";
inline constexpr const char* kErrTooLarge = "too_large";   // over a documented ceiling
inline constexpr const char* kErrClosed = "closed";        // the ref was valid and is not any more

// Every capability that carries a payload decodes the same thing the same way,
// so it is written once. Bytes cross as integers (midi_capability.cpp set the
// precedent); anything outside a byte is a bug in the plugin worth naming
// rather than silently masking to 8 bits.
template <typename Byte>
bool bytes_from_json(const nlohmann::json& j, std::vector<Byte>& out) {
    if (!j.is_array()) return false;
    out.clear();
    out.reserve(j.size());
    for (const auto& v : j) {
        if (!v.is_number_integer()) return false;
        const long long n = v.get<long long>();
        if (n < 0 || n > 255) return false;
        out.push_back(static_cast<Byte>(n));
    }
    return true;
}

// And the reverse, for everything that hands bytes back.
inline nlohmann::json bytes_to_json(const unsigned char* data, std::size_t n) {
    nlohmann::json out = nlohmann::json::array();
    for (std::size_t i = 0; i < n; ++i) out.push_back(static_cast<int>(data[i]));
    return out;
}

// A resource a plugin opened, always owned by the pair (client, plugin) and
// named by the ref the panel minted. Nothing here knows about Qt or OBS: the
// impure half lives behind the seams each capability is handed.
class Capability {
public:
    virtual ~Capability() = default;
    virtual CapabilityResult call(const CapabilityCall& c) = 0;
    // Close what (client, plugin) opened. An empty string on an axis means every
    // value of that axis: a panel leaving is (that client, all plugins) and
    // disabling a plugin is (all clients, that plugin), because the enabled list
    // belongs to the machine. A capability that owns nothing keeps the no-op.
    virtual void release(const std::string& client, const std::string& plugin) {
        (void)client;
        (void)plugin;
    }
    // One resource by name. Reached through the registry's universal "close"
    // method, so a plugin learns a single verb for every capability.
    virtual void close_ref(const std::string& client, const std::string& plugin,
                           const std::string& ref) {
        (void)client;
        (void)plugin;
        (void)ref;
    }
};

class CapabilityRegistry {
public:
    void add(const std::string& name, std::unique_ptr<Capability> cap);
    bool has(const std::string& name) const;
    std::vector<std::string> names() const;
    CapabilityResult dispatch(const CapabilityCall& c);
    void release(const std::string& client, const std::string& plugin);

private:
    std::map<std::string, std::unique_ptr<Capability>> caps_;
};

}  // namespace spectra::host

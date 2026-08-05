// SPDX-License-Identifier: GPL-3.0
#pragma once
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

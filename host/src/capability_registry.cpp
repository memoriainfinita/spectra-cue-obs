// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/capability_registry.h>

#include <spectra_host/plugin_manifest.h>   // plugin_id_valid

namespace spectra::host {

void CapabilityRegistry::add(const std::string& name, std::unique_ptr<Capability> cap) {
    caps_[name] = std::move(cap);
}

bool CapabilityRegistry::has(const std::string& name) const {
    return caps_.find(name) != caps_.end();
}

std::vector<std::string> CapabilityRegistry::names() const {
    std::vector<std::string> out;
    for (const auto& entry : caps_) out.push_back(entry.first);
    return out;
}

CapabilityResult CapabilityRegistry::dispatch(const CapabilityCall& c) {
    // Owner first: a resource opened without a (client, plugin) pair could never
    // be closed, so this fails closed before any capability code runs.
    if (c.client.empty() || c.plugin.empty() || !plugin_id_valid(c.plugin))
        return CapabilityResult::bad(kErrBadCall);
    auto it = caps_.find(c.capability);
    if (it == caps_.end()) return CapabilityResult::bad(kErrUnknownCapability);
    if (c.method == "close") {
        if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
        it->second->close_ref(c.client, c.plugin, c.ref);
        return CapabilityResult::good();
    }
    return it->second->call(c);
}

void CapabilityRegistry::release(const std::string& client, const std::string& plugin) {
    for (auto& entry : caps_) entry.second->release(client, plugin);
}

}  // namespace spectra::host

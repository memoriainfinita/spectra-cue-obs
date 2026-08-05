// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>

#include <spectra_host/capability_registry.h>

namespace spectra::host {

// Per-plugin data.json inside the plugin's own folder. Convenience for the
// common case, not a barrier: fs (a later phase) can write anywhere. Owned by
// the plugin, not by the client -- two panels running the same plugin share it,
// like every other file on the machine.
class StoreCapability : public Capability {
public:
    explicit StoreCapability(std::filesystem::path plugins_root)
        : root_(std::move(plugins_root)) {}
    CapabilityResult call(const CapabilityCall& c) override;

private:
    std::filesystem::path path_for(const std::string& plugin) const;
    std::filesystem::path root_;
};

}  // namespace spectra::host

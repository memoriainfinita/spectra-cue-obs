// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/store_capability.h>

#include <fstream>

#include <spectra_host/plugin_manifest.h>   // plugin_id_valid

namespace spectra::host {

std::filesystem::path StoreCapability::path_for(const std::string& plugin) const {
    // The id is validated here as well as in dispatch: this is the call that
    // turns it into a path, and a second guard on the same rule is cheap next
    // to writing outside the plugins root.
    if (!plugin_id_valid(plugin)) return {};
    return root_ / plugin / "data.json";
}

CapabilityResult StoreCapability::call(const CapabilityCall& c) {
    auto path = path_for(c.plugin);
    if (path.empty()) return CapabilityResult::bad(kErrBadCall);

    if (c.method == "get") {
        std::ifstream f(path);
        if (!f) return CapabilityResult::good(nlohmann::json::object());
        nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
        // Unreadable reads as empty: a plugin that cannot start because its own
        // store got truncated is worse than one that starts fresh, and the next
        // set overwrites it anyway.
        if (j.is_discarded() || !j.is_object())
            return CapabilityResult::good(nlohmann::json::object());
        return CapabilityResult::good(std::move(j));
    }
    if (c.method == "set") {
        if (!c.args.contains("data") || !c.args["data"].is_object())
            return CapabilityResult::bad(kErrBadArgs);
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream f(path, std::ios::trunc);
        if (!f) return CapabilityResult::bad("write_failed");
        f << c.args["data"].dump(2);
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

}  // namespace spectra::host

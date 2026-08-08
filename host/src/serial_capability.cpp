// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/serial_capability.h>

#include <algorithm>

namespace spectra::host {

CapabilityResult SerialCapability::call(const CapabilityCall& c) {
    if (c.method == "list") return do_list(c);
    if (c.method == "open") return do_open(c);
    if (c.method == "write") return do_write(c);
    // "close" never reaches here: CapabilityRegistry::dispatch turns it into
    // close_ref before any capability code runs.
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult SerialCapability::do_list(const CapabilityCall&) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& p : factory_->list())
        arr.push_back({{"path", p.path}, {"name", p.name.empty() ? p.path : p.name}});
    return CapabilityResult::good(nlohmann::json{{"ports", std::move(arr)}});
}

CapabilityResult SerialCapability::do_open(const CapabilityCall&) {
    return CapabilityResult::bad(kErrUnknownMethod);   // Task 2
}

CapabilityResult SerialCapability::do_write(const CapabilityCall&) {
    return CapabilityResult::bad(kErrUnknownMethod);   // Task 2
}

void SerialCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    ports_.erase(std::remove_if(ports_.begin(), ports_.end(),
                                [&](const std::unique_ptr<Port>& x) {
                                    return (client.empty() || x->client == client) &&
                                           (plugin.empty() || x->plugin == plugin);
                                }),
                 ports_.end());
}

void SerialCapability::close_ref(const std::string& client, const std::string& plugin,
                                 const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    ports_.erase(std::remove_if(ports_.begin(), ports_.end(),
                                [&](const std::unique_ptr<Port>& x) {
                                    return x->client == client && x->plugin == plugin &&
                                           x->ref == ref;
                                }),
                 ports_.end());
}

}  // namespace spectra::host

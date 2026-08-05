// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/http_sender.h>

namespace spectra::host {

// HTTP for plugins: any verb, any url, and the reply back on the ref. In-flight
// requests are owned by (client, plugin) so a reply for a panel that already
// left is dropped instead of written to a socket nobody is reading.
class HttpCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    HttpCapability(HttpSender* sender, EventSink sink)
        : sender_(sender), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct InFlight {
        std::string client;
        std::string plugin;
        std::string ref;
    };
    bool still_wanted(const InFlight& f);

    HttpSender* sender_;
    EventSink sink_;
    std::vector<InFlight> flights_;
    std::mutex mutex_;
};

}  // namespace spectra::host

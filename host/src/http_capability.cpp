// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/http_capability.h>

#include <algorithm>

namespace spectra::host {

CapabilityResult HttpCapability::call(const CapabilityCall& c) {
    if (c.method != "request") return CapabilityResult::bad(kErrUnknownMethod);
    // No ref means the reply would have nowhere to go, and a plugin that cannot
    // read the answer is asking for a fire-and-forget it did not say it wanted.
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("url") || !c.args["url"].is_string() ||
        c.args["url"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);

    // Built here rather than through http_request::resolve, which joins a named
    // show destination with a cue's path: a plugin has neither.
    http_request::ResolvedRequest req;
    req.url = c.args["url"].get<std::string>();
    req.method = "GET";
    if (c.args.contains("method")) {
        if (!c.args["method"].is_string()) return CapabilityResult::bad(kErrBadArgs);
        req.method = c.args["method"].get<std::string>();
    }
    if (c.args.contains("body")) {
        if (!c.args["body"].is_string()) return CapabilityResult::bad(kErrBadArgs);
        req.body = c.args["body"].get<std::string>();
    }
    if (c.args.contains("headers")) {
        if (!c.args["headers"].is_object()) return CapabilityResult::bad(kErrBadArgs);
        for (const auto& item : c.args["headers"].items()) {
            if (!item.value().is_string()) return CapabilityResult::bad(kErrBadArgs);
            req.headers.push_back(spectra::HttpHeader{item.key(), item.value().get<std::string>()});
        }
    }
    if (!sender_) return CapabilityResult::bad("no_http");

    const InFlight flight{c.client, c.plugin, c.ref};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        flights_.push_back(flight);
    }
    sender_->send_raw(req, [this, flight](const HttpReply& reply) {
        if (!still_wanted(flight)) return;   // the panel left while it was in flight
        if (!sink_) return;
        sink_(flight.client, nlohmann::json{{"type", "plugin_event"},
                                            {"plugin", flight.plugin},
                                            {"capability", "http"},
                                            {"ref", flight.ref},
                                            {"payload", {{"status", reply.status},
                                                         {"body", reply.body},
                                                         {"error", reply.error}}}});
    });
    return CapabilityResult::good();
}

// Consumes the flight: a reply arrives once, and leaving it in the list would
// grow it for the life of the session.
bool HttpCapability::still_wanted(const InFlight& f) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(flights_.begin(), flights_.end(), [&](const InFlight& x) {
        return x.client == f.client && x.plugin == f.plugin && x.ref == f.ref;
    });
    if (it == flights_.end()) return false;
    flights_.erase(it);
    return true;
}

void HttpCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return (client.empty() || f.client == client) &&
                                             (plugin.empty() || f.plugin == plugin);
                                  }),
                   flights_.end());
}

void HttpCapability::close_ref(const std::string& client, const std::string& plugin,
                               const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return f.client == client && f.plugin == plugin &&
                                             f.ref == ref;
                                  }),
                   flights_.end());
}

}  // namespace spectra::host

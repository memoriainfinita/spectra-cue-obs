// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/plugin_event_queue.h>

#include <algorithm>

namespace spectra::host {

void PluginEventQueue::push(const std::string& client, nlohmann::json payload) {
    std::lock_guard<std::mutex> lock(mutex_);
    ClientQueue& q = clients_[client];

    const std::string ref = payload.contains("ref") && payload["ref"].is_string()
                                ? payload["ref"].get<std::string>()
                                : std::string();
    if (ref.empty()) {
        // No ref means nothing addresses it and nothing can evict it: a reply
        // or a lifecycle notice is not a stream and has no newer version.
        q.unrefed.push_back(std::move(payload));
        return;
    }

    if (q.buckets.find(ref) == q.buckets.end()) q.order.push_back(ref);
    Bucket& b = q.buckets[ref];
    if (b.plugin.empty() && payload.contains("plugin") && payload["plugin"].is_string())
        b.plugin = payload["plugin"].get<std::string>();
    if (b.capability.empty() && payload.contains("capability") &&
        payload["capability"].is_string())
        b.capability = payload["capability"].get<std::string>();

    b.events.push_back(std::move(payload));
    while (b.events.size() > depth_) {
        b.events.erase(b.events.begin());
        ++b.dropped;
    }
}

std::vector<PluginEventQueue::Batch> PluginEventQueue::drain() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Batch> out;
    for (auto& entry : clients_) {
        ClientQueue& q = entry.second;
        Batch batch;
        batch.client = entry.first;
        for (const std::string& ref : q.order) {
            Bucket& b = q.buckets[ref];
            for (auto& e : b.events) batch.events.push_back(std::move(e));
            b.events.clear();
        }
        for (auto& e : q.unrefed) batch.events.push_back(std::move(e));
        q.unrefed.clear();
        // Drop notices last: they describe the batch that just went out, and a
        // plugin reading them wants the surviving events first.
        for (const std::string& ref : q.order) {
            Bucket& b = q.buckets[ref];
            if (b.dropped == 0) continue;
            // Same envelope as any other event on this ref: the panel routes by
            // type and a second type would be logged instead of delivered.
            batch.events.push_back(nlohmann::json{{"type", "plugin_event"},
                                                  {"plugin", b.plugin},
                                                  {"capability", b.capability},
                                                  {"ref", ref},
                                                  {"payload", {{"dropped", b.dropped}}}});
            b.dropped = 0;
        }
        if (!batch.events.empty()) out.push_back(std::move(batch));
    }
    return out;
}

bool PluginEventQueue::empty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& entry : clients_) {
        if (!entry.second.unrefed.empty()) return false;
        for (const auto& b : entry.second.buckets)
            if (!b.second.events.empty() || b.second.dropped > 0) return false;
    }
    return true;
}

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// Where plugin events wait between the thread that produced them and the Qt
// thread that writes them. Before this, every datagram was its own queued
// invoke plus its own write and flush; a lighting stream at Art-Net rates made
// that the busiest thing on the GUI thread. Batching costs one tick of latency
// and loses nothing.
//
// Dropping is the last resort, not the mechanism: it only happens when a ref
// has more than `depth` events still unwritten, which means the socket to that
// panel is not draining. The oldest go first -- in a stream of messages the
// newest is the one still worth having -- and the plugin is told how many.
class PluginEventQueue {
public:
    struct Batch {
        std::string client;
        std::vector<nlohmann::json> events;
    };

    explicit PluginEventQueue(std::size_t depth = 256) : depth_(depth) {}

    // Thread-safe: capabilities push from their own I/O threads.
    void push(const std::string& client, nlohmann::json payload);
    // Everything pending, grouped by client, in arrival order. Clears the queue
    // and appends, per ref that overflowed since the last drain, one ordinary
    // plugin_event carrying payload.dropped.
    std::vector<Batch> drain();
    bool empty() const;

private:
    struct Bucket {
        std::vector<nlohmann::json> events;
        std::size_t dropped{0};
        std::string plugin;       // remembered for the drop notice
        std::string capability;
    };
    struct ClientQueue {
        std::vector<std::string> order;            // refs in first-arrival order
        std::map<std::string, Bucket> buckets;     // by ref
        std::vector<nlohmann::json> unrefed;
    };

    std::size_t depth_;
    std::map<std::string, ClientQueue> clients_;
    mutable std::mutex mutex_;
};

}  // namespace spectra::host

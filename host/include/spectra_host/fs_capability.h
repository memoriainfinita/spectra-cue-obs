// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/async_runner.h>
#include <spectra_host/capability_registry.h>

namespace spectra::host {

// The filesystem for plugins: no folder restriction, by decision (the trust
// model is the enabled switch and safe mode, not a permission dialog). The
// bridge keeps this loopback-only, which is a limit on who may ask, not on what a
// plugin may do.
//
// list is synchronous because a directory read is bounded; read and write are
// not, so they answer on the ref.
class FsCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    // A read that loads the file, escapes it to JSON and writes it out would do
    // all three on whichever thread it landed on; 4 MB is the point past which
    // that stops being a capability and becomes a stall.
    static constexpr std::size_t kMaxReadBytes = 4u * 1024u * 1024u;
    // And even under the ceiling it goes out in pieces: a byte costs up to four
    // characters as a JSON integer, so one event for a whole file is a frame
    // four times its size written and flushed in a single go.
    static constexpr std::size_t kChunkBytes = 64u * 1024u;

    FsCapability(Async async, EventSink sink)
        : async_(std::move(async)), sink_(std::move(sink)) {}
    ~FsCapability() override;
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
    // Split in two because a read now delivers more than once: consuming the
    // flight on the first chunk would make every chunk after it look like a
    // reply for a panel that had left, and the file would silently truncate.
    bool alive(const InFlight& f);    // does not consume
    bool finish(const InFlight& f);   // consumes; the last word on this ref
    void deliver(const InFlight& f, nlohmann::json payload);

    Async async_;
    EventSink sink_;
    std::vector<InFlight> flights_;
    std::mutex mutex_;
};

}  // namespace spectra::host

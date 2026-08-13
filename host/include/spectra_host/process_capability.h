// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/child_process.h>

namespace spectra::host {

// Child processes for plugins. No folder or program restriction, by the same
// trust decision as fs; the bridge keeps it loopback-only, so the limit is on who
// may ask, not on what may be run.
//
// A child dies with its owner, like every other resource here. That is a
// heavier act than closing a socket and it is deliberate: a process nobody can
// see, address or stop is worse than one that ends when the panel that started
// it goes away. Whatever must survive the panel is declared, not spawned.
class ProcessCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    ProcessCapability(ChildProcessFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Child {
        std::string client;
        std::string plugin;
        std::string ref;
        std::unique_ptr<ChildProcess> proc;
    };

    CapabilityResult do_spawn(const CapabilityCall& c);
    CapabilityResult do_write(const CapabilityCall& c);
    CapabilityResult do_kill(const CapabilityCall& c);
    // Removes the matching children under the lock and kills them outside it.
    std::vector<std::unique_ptr<Child>> take(const std::function<bool(const Child&)>& match);

    ChildProcessFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Child>> children_;
    std::mutex mutex_;
};

}  // namespace spectra::host

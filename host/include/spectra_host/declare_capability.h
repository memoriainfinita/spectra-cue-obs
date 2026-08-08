// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>

#include <spectra_host/capability_registry.h>
#include <spectra_host/declarations.h>

namespace spectra::host {

// Host-side bindings a plugin asks for: a trigger and a feedback that keep
// working once the panel that declared them is gone.
//
// Two threads meet here and neither is allowed to wait for the other. Dispatch
// runs on the Qt thread (bridge_server serves plugin_call there), while the
// table is read by dispatch_trigger and FeedbackDriver on the engine thread.
// So: validate here, synchronously, because the panel is waiting for an answer;
// mutate through the post, on the thread that reads. No lock touches the thread
// that carries the show.
//
// Which means the capability cannot ask the table how many a plugin has -- the
// answer would be stale by exactly the calls still queued, and a plugin firing
// its whole budget in one turn would sail past the cap. It keeps its own index
// of accepted ids instead: authoritative, Qt-thread-only, and the same thing
// undeclare needs to answer not_found without a round trip.
class DeclareCapability : public Capability {
public:
    using EnginePost = std::function<void(std::function<void()>)>;

    DeclareCapability(DeclarationTable* table, EnginePost post)
        : table_(table), post_(std::move(post)) {}

    CapabilityResult call(const CapabilityCall& c) override;
    // Only the plugin axis. A panel leaving (client, "") must change nothing:
    // outliving that is the entire reason this capability exists. Disabling or
    // reloading a plugin ("", plugin) takes everything it declared.
    void release(const std::string& client, const std::string& plugin) override;

private:
    CapabilityResult declare_trigger(const CapabilityCall& c);
    CapabilityResult declare_feedback(const CapabilityCall& c);
    CapabilityResult undeclare(const CapabilityCall& c);
    // Charges the id against the plugin's budget. false = over the cap.
    bool reserve(const std::string& plugin, const std::string& id);

    DeclarationTable* table_;
    EnginePost post_;
    std::map<std::string, std::set<std::string>> ids_;   // plugin -> declared ids
};

}  // namespace spectra::host

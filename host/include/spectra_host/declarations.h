// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include <spectra/show.h>   // TriggerSource, TriggerAction, FeedbackState

namespace spectra::host {

// A binding a plugin asked the host to keep. Unlike everything else a plugin
// registers, this outlives the panel that asked for it -- that is the whole
// reason it exists, and why it is not in the panel's ledger: a trigger that
// stopped working when the operator closed the dock would be useless for the
// only job it has.
struct DeclaredTrigger {
    std::string plugin;
    std::string id;
    spectra::TriggerSource source;
    spectra::TriggerAction action;
};

// The feedback half. It deliberately does NOT reuse FeedbackBinding: that one
// addresses a MidiDestination id, resolved against the map the host keeps synced
// from the show, and a plugin's MIDI is its own -- MidiSender::send_raw exists
// for exactly this. Widening the core struct with a port name would drag show_io
// and format_version along for a field that is never written to a file.
struct DeclaredFeedback {
    std::string plugin;
    std::string id;
    spectra::FeedbackState state;
    std::string port;          // output port by name, for send_raw
    std::string type{"note_on"};
    int channel{1};
    int number{0};
    int on_value{127};
    int off_value{0};
};

// Walked once per inbound message on the engine thread, which is the thread that
// carries the show: a plugin declaring inside a loop would tax the performance,
// not itself. Per plugin, counting both kinds.
inline constexpr std::size_t kMaxDeclarationsPerPlugin = 64;

// Accepted only if source_matches / feedback_active / action_to_command can
// actually do something with it. Nothing validated these before: an unknown kind
// simply never matched, which for a binding made in the UI is visible and for one
// declared by code with the panel closed is a dead line nobody finds until the
// show.
bool trigger_source_kind_valid(const std::string& kind);
bool trigger_action_kind_valid(const std::string& kind);
bool feedback_state_kind_valid(const std::string& kind);

// FeedbackDriver caches by binding id and the show's own bindings share that map,
// so a plugin that picked the id of a show binding would steal its cache entry.
std::string declaration_key(const std::string& plugin, const std::string& id);

// Indexed by (plugin, id): the last write wins instead of appending. Two panels
// running the same plugin both call activate, and dispatch_trigger applies every
// binding whose source matches, so appending would mean two GOs per note -- and
// three with three panels. With the index the result is the same however many
// panels are open, which is why the id is the plugin's to choose and mandatory.
//
// Single-threaded by construction: mutations arrive posted to the engine thread,
// which is also the only thread that reads it.
class DeclarationTable {
public:
    // false when the cap is reached. Overwriting an id already present is always
    // allowed, or a plugin that filled its budget could never correct itself.
    bool set_trigger(DeclaredTrigger t);
    bool set_feedback(DeclaredFeedback f);

    // One id, either kind: the plugin calls undeclare(id) and should not have to
    // remember which of the two it was.
    bool remove(const std::string& plugin, const std::string& id);
    void remove_plugin(const std::string& plugin);

    const std::vector<DeclaredTrigger>& triggers() const { return triggers_; }
    const std::vector<DeclaredFeedback>& feedback() const { return feedback_; }
    std::size_t count_for(const std::string& plugin) const;

private:
    // Linear find on purpose: the cap is small, and the read path walks the whole
    // vector on every inbound message anyway.
    std::vector<DeclaredTrigger> triggers_;
    std::vector<DeclaredFeedback> feedback_;
};

}  // namespace spectra::host

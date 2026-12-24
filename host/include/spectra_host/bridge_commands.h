// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra/show_io.h>   // RelinkEntry
#include <spectra_host/declarations.h>
#include <spectra_host/inbound_message.h>
#include <spectra_host/osc_sender.h>
#include <spectra_host/midi_sender.h>
#include <spectra_host/http_sender.h>

namespace spectra { class Engine; }

namespace spectra::host {

class BusManager;

// Per-session host state owned by the engine thread.
struct SessionState {
    std::filesystem::path show_path;   // empty = never saved
    // Input-trigger runtime state (engine-thread-owned, never persisted):
    bool learning{false};                          // Learn mode armed
    std::optional<InboundMessage> last_captured;   // last message while learning
    // While Learn is armed no trigger fires, so it must not outlive the panel
    // that armed it: a reload or a crash never sends learn_stop. learn_start and
    // every learn_poll renew the lease; unset means armed without one.
    static constexpr std::chrono::seconds kLearnLease{5};
    std::optional<std::chrono::steady_clock::time_point> learn_seen;
    // Disarms Learn if its lease ran out. Returns whether it is still armed.
    bool learn_active(std::chrono::steady_clock::time_point now) {
        if (learning && learn_seen && now - *learn_seen > kLearnLease) {
            learning = false;
            last_captured.reset();
        }
        return learning;
    }
    std::map<std::string, int> cc_last;            // CC rising-edge state, key "ch:number"
};

struct CommandResult {
    bool ok{false};
    std::string error;
    nlohmann::json data;               // optional payload, merged by result_json
};

// Everything a command may reach. `buses`/`session` are null in pure command
// tests; the file and bus commands require them.
struct BridgeContext {
    spectra::Engine& engine;
    BusManager* buses{nullptr};
    SessionState* session{nullptr};
    OscSender* osc{nullptr};   // OSC output sender; kept synced with show.osc_destinations
    MidiSender* midi{nullptr}; // MIDI output sender; kept synced with show.midi_destinations
    HttpSender* http{nullptr}; // HTTP output sender; kept synced with show.http_destinations
    // Bindings plugins declared. Not in the show and never persisted: the plugin
    // is the source of truth for its own declaration, and writing them to the
    // file would make opening the show on a machine without that plugin drag
    // orphan bindings nobody could account for. Last member so the existing
    // aggregate initialisations keep compiling.
    DeclarationTable* declarations{nullptr};
};

// Runs ON THE ENGINE THREAD (the transport posts it). ok=true means accepted
// and executed against the engine's queue semantics; outcomes still travel as
// events (spec: the UI never assumes success). open_show/pick_file are
// transport-only for their dialog halves.
CommandResult apply_command(BridgeContext& ctx, const nlohmann::json& body);

// Load + Engine::load_show + playhead to the first cue of the active list
// (user decision). Runs on the engine thread.
// Media targets missing on disk come back relinked by filename under the show
// folder (core load_show); a relinked show opens dirty so saving persists the
// fix. `relinked` (optional) receives what changed, for logging.
CommandResult open_show_on_engine(BridgeContext& ctx, const std::filesystem::path& path,
                                  bool force, bool from_autosave,
                                  std::vector<spectra::RelinkEntry>* relinked = nullptr);

// Path resolution: explicit arg > session path > {false,"need_path"} (the
// transport opens Save As and re-posts). Writes from the engine thread —
// accepted: autosave already does, and shows are small documents.
CommandResult save_show_on_engine(BridgeContext& ctx,
                                  std::optional<std::filesystem::path> path);
// Timer tick body: autosave when modified and a session path exists.
void autosave_on_engine(BridgeContext& ctx);

nlohmann::json result_json(const CommandResult& r);

}  // namespace spectra::host

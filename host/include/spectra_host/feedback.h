// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <spectra/show.h>
#include <spectra_host/declarations.h>

namespace spectra { class Engine; class EngineThread; class EventBus; }

namespace spectra::host {

class MidiSender;

// Resolve an Action Buttons cell (in the active set) to its cue id, or "".
// Shared by press_button and feedback (spec 2026-07-29).
std::string resolve_button_cue(const spectra::Show& show, int page, int row, int col);

// True when the feedback state is currently "on": cue -> a live instance;
// transport -> paused (op "resume"/"play" inverts); action_button -> the cell's
// cue is live.
bool feedback_active(spectra::Engine& engine, const spectra::FeedbackState& state);

// Lights control-surface LEDs from spectra state. The bus listener runs on the
// engine thread but without an Engine&, so a relevant event posts a reevaluate
// to the engine thread (mold: the trigger handler) where Engine& and the
// MidiSender are safe to touch.
class FeedbackDriver {
public:
    // Live wiring: subscribe to the bus.
    FeedbackDriver(spectra::EngineThread& eng, spectra::EventBus& bus, MidiSender& midi);
    // Test wiring: no bus/thread; call reevaluate() directly.
    explicit FeedbackDriver(MidiSender& midi);
    ~FeedbackDriver();

    // Walk show.feedback, diff against the cache, send note/cc on change.
    // reset=true clears the cache first (forces a full resend for LED sync).
    void reevaluate(spectra::Engine& engine, bool reset);
    // Post a reset reevaluate to the engine thread (used after a port rescan).
    void resync();

    // What plugins declared. A setter and not a third constructor: there are
    // already two, and every call site would have to choose between them for a
    // pointer most of them do not have.
    void set_declarations(DeclarationTable* d) { declarations_ = d; }

private:
    static bool relevant(int event_type);
    spectra::EngineThread* eng_{nullptr};
    spectra::EventBus* bus_{nullptr};
    MidiSender& midi_;
    std::uint64_t sub_{0};
    DeclarationTable* declarations_{nullptr};
    std::map<std::string, bool> last_;   // binding id -> last active
    // Bindings whose last send went nowhere. Kept so the failure is reported
    // once and not on every transition; a successful send removes the key.
    std::set<std::string> failing_;
};

}  // namespace spectra::host

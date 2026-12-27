// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <spectra/clock.h>
#include <spectra/commands.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra/events.h>
#include <spectra/log.h>
#include <spectra/show.h>
#include <spectra/timeline.h>

namespace spectra {

// How a cue is fired. `direct` is how Action Buttons fire (spec §4): retrigger
// policy applies, but no next actions and no playhead movement.
enum class TriggerMode { sequence, direct };

struct LiveInfo {
    std::string cue_id;
    CueState state;
    bool paused;
    bool vamping{false};
    int loops_done{0};
    int loops_total{1};
};

// Full engine state for a reconnecting UI (spec §5).
struct EngineSnapshot {
    std::vector<LiveInfo> live;
    std::vector<std::pair<std::string, std::string>> playheads;  // list_id, cue_id
    std::string active_list_id;
    std::string active_set_id;
    std::vector<std::string> broken;
    bool transport_paused{false};
    bool modified{false};
    // Load to Time: the start offset armed on a stopped cue, if any (spec: Timeline
    // seek). Lets a reconnecting UI show where GO will start. Never serialized to disk.
    std::optional<std::string> armed_cue_id;
    Ms armed_position{0};
};

class Engine {
public:
    Engine(Clock& clock, CueTypeRegistry& registry, EventBus& bus);

    Show& show() { return show_; }
    Timeline& timeline() { return timeline_; }

    void load_show(Show show);  // replaces the open show; always opens cold

    // Advance scheduled work and reap finished instances. The engine
    // thread (task 18) calls this in its loop; tests call it directly.
    void tick();

    void go();                                  // GO on the active list
    void select(const std::string& cue_id);     // move that list's playhead
    void select_next();   // playhead one step down the flattened tree (clamps;
    void select_prev();   // no playhead: next selects the first cue)
    void set_active_list(const std::string& list_id);
    void set_active_set(const std::string& set_id);

    void trigger(const std::string& cue_id, TriggerMode mode = TriggerMode::sequence);
    void panic();                             // stop-all with panic fade (spec §1)
    void cut_all();                           // stop-all at once, no fade and no panic event
    void set_panic_fade(Ms fade) { panic_fade_ = fade; }
    Ms panic_fade() const { return panic_fade_; }
    void pause_all();
    void resume_all();
    bool is_paused(const std::string& cue_id) const;
    void stop(const std::string& cue_id);
    void pause(const std::string& cue_id);
    void resume(const std::string& cue_id);
    void devamp(const std::string& cue_id);
    void fade_to(const std::string& cue_id, const std::string& param, double value,
                 const Curve& curve, Ms duration);

    // Emit a transient error against a cue (e.g. an async network failure whose
    // cue instance already finished). Unlike mark_broken it does NOT flag the
    // cue broken — it is a notice, not a validity change.
    void report_error(const std::string& cue_id, const std::string& message);

    // Reposition playback. Live leaf: seek its source(s). Live timeline group:
    // reconcile children (Task 4). Stopped cue: arm a start offset (Task 5).
    // Transport, never undo.
    void seek(const std::string& cue_id, Ms position);

    // Corner-pin (spec 2026-07-24). Preview = an isolated instance kept OUT of
    // live_ (never in the snapshot, live_count, choke or auto-follow), frozen at
    // its in-point, for warp calibration. set_corner_pin applies raw corners to
    // the preview and to any live instances of the cue. Transport, never undo.
    void preview_corner_pin(const std::string& cue_id, bool on);
    void set_corner_pin(const std::string& cue_id, const std::array<double, 8>& corners);

    // Preview transport: drive the isolated warp-preview
    // instance so the calibrating surface can be played/paused/scrubbed. No-ops
    // when no preview is active. Position/duration ride preview_state for the UI.
    void preview_play();
    void preview_pause();
    void preview_seek(Ms position);
    struct PreviewState {
        bool active{false};
        std::string cue_id;
        bool playing{false};
        std::optional<Ms> position;
        std::optional<Ms> duration;
    };
    PreviewState preview_state() const;

    void update_cue(const Cue& edited);           // live-safe edit (spec §1)
    void remove_cue(const std::string& cue_id);   // stops instances, then erases

    // Undo/redo: every show edit is a command; transport never is (spec §1).
    void execute_command(std::unique_ptr<Command> cmd);
    bool undo();
    bool redo();
    UndoStack& undo_stack() { return undo_stack_; }

    // Modified flag: history position + sticky external flag.
    bool show_modified() const { return undo_stack_.is_dirty(); }
    void mark_show_saved();       // after a successful save
    void mark_external_dirty();   // mutations outside the history (bus fader)

    CueTypeRegistry& registry() { return registry_; }

    std::size_t live_count(const std::string& cue_id) const;
    std::vector<CueState> live_states(const std::string& cue_id) const;

    // Effective duration for display (spec §1, §4): override, else the
    // cue-type's report; groups derive it from their children and ignore
    // their own override. nullopt when any needed piece is unknown.
    std::optional<Ms> cue_duration(const std::string& cue_id) const;

    // Intrinsic duration ignoring duration_override and the out-point: media
    // reports its probe length, image/loop report nullopt (no natural cap).
    std::optional<Ms> cue_natural_duration(const std::string& cue_id) const;

    // Robustness (spec §5): broken cues, validation, log, resync snapshot.
    bool is_broken(const std::string& cue_id) const { return broken_.count(cue_id) > 0; }
    void validate_all();
    // Re-check one cue after an edit (e.g. relink); updates broken_ without
    // emitting. The badge refreshes via the show_edited resync.
    void revalidate_cue(const std::string& id);
    void set_logger(Logger* logger) { logger_ = logger; }

    // Cue-type callbacks may fire on any thread (a media source ends on an
    // OBS thread). The marshaler hops the callback body onto the engine
    // thread; default runs inline for single-threaded tests (spec §5).
    void set_marshaler(std::function<void(std::function<void()>)> marshal) {
        marshal_ = std::move(marshal);
    }

    EngineSnapshot snapshot() const;

private:
    void select_step(int step);

    struct Live {
        std::uint64_t serial{0};
        std::string cue_id;
        Cue snapshot;                        // edits apply on next start (spec §1)
        std::unique_ptr<CueInstance> media;  // null while pre-waiting, and for groups
        CueState state{CueState::idle};
        bool finished{false};       // media (or duration) ended
        bool postwait_done{true};   // task 9 manages the post-wait timer
        bool out_of_sequence{false};  // direct trigger: no next action, no playhead
        std::uint64_t parent_serial{0};  // group instance that started this
        int children_pending{0};         // group bookkeeping (task 10)
        std::size_t playlist_index{0};   // group bookkeeping (task 10)
        std::vector<std::size_t> playlist_order;  // child play order, one pass
        bool fading_out{false};          // stop() is ramping this instance out
        bool paused{false};              // per-cue or global pause is holding it
        Ms elapsed{0};   // timeline group playhead accumulator
        Ms last_now{0};  // last tick time seen, to advance elapsed only when running
    };
    using LivePtr = std::shared_ptr<Live>;

    LivePtr start_instance(const Cue& cue, std::uint64_t parent_serial = 0,
                           bool out_of_sequence = false,
                           std::optional<Ms> delay_override = std::nullopt);
    void begin(const LivePtr& live);           // actual start (after pre-wait)
    void begin_group(const LivePtr& live);
    void seek_group(const LivePtr& group, Ms position);
    // Set or clear the Load-to-Time armed offset, emitting cue_armed so the UI
    // mirrors it (empty cue_id = cleared). Single source for every armed_ change.
    void set_armed(std::optional<std::pair<std::string, Ms>> a);
    void build_playlist_order(const LivePtr& live, const Cue& g, std::size_t boundary);
    void handle_finished(const LivePtr& live);
    void postwait_elapsed(std::uint64_t serial);
    std::string next_after(const std::string& cue_id);
    void begin_control(const LivePtr& live);
    void trigger_cue(const Cue& cue, TriggerMode mode);   // cue may be a modified copy
    void choke(const Cue& cue);   // stop live cues sharing cue.choke_group
    std::string default_fade_param_of(const std::string& cue_id) const;
    void hard_stop(const std::string& cue_id);
    void finish_if_complete(const LivePtr& live);
    void stop_now(const LivePtr& live);
    void child_done(std::uint64_t group_serial);
    void mark_done(const LivePtr& live);
    std::vector<LivePtr> children_of(std::uint64_t group_serial) const;
    void pause_live(const LivePtr& live);
    void resume_live(const LivePtr& live);
    std::optional<Ms> duration_of_cue(const Cue& cue) const;
    LivePtr by_serial(std::uint64_t serial) const;
    std::vector<LivePtr> live_of(const std::string& cue_id) const;
    void emit(EventType type, const std::string& cue_id, const std::string& msg = "");
    void emit_modified_if_changed(bool was_dirty);
    void mark_broken(const std::string& cue_id, const std::string& reason);
    // Steps the playhead off every cue that is about to disappear, skipping
    // candidates that are themselves in the doomed set.
    void move_playhead_off(const std::vector<std::string>& doomed);
    void reap();

    Clock& clock_;
    CueTypeRegistry& registry_;
    EventBus& bus_;
    Timeline timeline_;
    Show show_;
    std::vector<LivePtr> live_;
    std::uint64_t next_serial_{1};
    std::mt19937 rng_{std::random_device{}()};  // playlist shuffle order
    Ms panic_fade_{500};
    Ms panic_until_{0};
    bool transport_paused_{false};
    // Load to Time: a single transient start offset for the playhead cue,
    // applied at begin() and cleared on start or playhead move. Never serialized.
    std::optional<std::pair<std::string, Ms>> armed_;
    // Corner-pin preview: an isolated instance for warp calibration, kept OUT of
    // live_ so it never enters the snapshot, live_count, choke or auto-follow.
    struct Preview {
        std::string cue_id;
        std::unique_ptr<CueInstance> media;
        bool playing{false};   // false = frozen at the in-point
    };
    Preview preview_;
    void preview_stop();   // tears down preview_ if any
    std::set<std::string> broken_;
    Logger* logger_{nullptr};
    std::function<void(std::function<void()>)> marshal_{
        [](std::function<void()> w) { w(); }};
    UndoStack undo_stack_;
};

}  // namespace spectra

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <spectra/clock.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra/events.h>
#include <spectra/show.h>
#include <spectra/timeline.h>

namespace spectra {

class Engine {
public:
    Engine(Clock& clock, CueTypeRegistry& registry, EventBus& bus);

    Show& show() { return show_; }
    Timeline& timeline() { return timeline_; }

    // Advance scheduled work and reap finished instances. The engine
    // thread (task 18) calls this in its loop; tests call it directly.
    void tick();

    void go();                                  // GO on the active list
    void select(const std::string& cue_id);     // move that list's playhead
    void set_active_list(const std::string& list_id);

    void trigger(const std::string& cue_id);
    void stop(const std::string& cue_id);
    void pause(const std::string& cue_id);
    void resume(const std::string& cue_id);
    void fade_to(const std::string& cue_id, const std::string& param, double value,
                 const Curve& curve, Ms duration);

    std::size_t live_count(const std::string& cue_id) const;
    std::vector<CueState> live_states(const std::string& cue_id) const;

    // Effective duration for display (spec §1, §4): override, else the
    // cue-type's report; groups derive it from their children and ignore
    // their own override. nullopt when any needed piece is unknown.
    std::optional<Ms> cue_duration(const std::string& cue_id) const;

private:
    struct Live {
        std::uint64_t serial{0};
        std::string cue_id;
        Cue snapshot;                        // edits apply on next start (spec §1)
        std::unique_ptr<CueInstance> media;  // null while pre-waiting, and for groups
        CueState state{CueState::idle};
        bool finished{false};       // media (or duration) ended
        bool postwait_done{true};   // task 9 manages the post-wait timer
        bool preview{false};        // task 12: no next action, no playhead
        std::uint64_t parent_serial{0};  // group instance that started this
        int children_pending{0};         // group bookkeeping (task 10)
        std::size_t playlist_index{0};   // group bookkeeping (task 10)
        bool fading_out{false};          // stop() is ramping this instance out
    };
    using LivePtr = std::shared_ptr<Live>;

    LivePtr start_instance(const Cue& cue, std::uint64_t parent_serial = 0);
    void begin(const LivePtr& live);           // actual start (after pre-wait)
    void begin_group(const LivePtr& live);
    void handle_finished(const LivePtr& live);
    void postwait_elapsed(std::uint64_t serial);
    std::string next_after(const std::string& cue_id);
    void begin_fade(const LivePtr& live);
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
    void reap();

    Clock& clock_;
    CueTypeRegistry& registry_;
    EventBus& bus_;
    Timeline timeline_;
    Show show_;
    std::vector<LivePtr> live_;
    std::uint64_t next_serial_{1};
};

}  // namespace spectra

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <spectra/clock.h>

namespace spectra {

enum class EventType {
    cue_started,
    cue_stopped,
    cue_finished,
    cue_progress,
    cue_broken,
    cue_error,
    cue_paused,
    cue_resumed,
    cue_devamped,       // a looping cue left its loop (tail plays to the out)
    playhead_moved,
    cue_armed,          // Load to Time: a start offset armed (or cleared) on a stopped cue
    active_list_changed,   // the active cue list changed (navigation, not an edit)
    active_set_changed,    // the active button set changed (navigation, not an edit)
    transport_paused,
    transport_resumed,
    panic,
    show_edited,
    show_loaded,
    show_modified_changed,
    bus_level,
};

inline const char* event_type_name(EventType t) {
    switch (t) {
    case EventType::cue_started: return "cue_started";
    case EventType::cue_stopped: return "cue_stopped";
    case EventType::cue_finished: return "cue_finished";
    case EventType::cue_progress: return "cue_progress";
    case EventType::cue_broken: return "cue_broken";
    case EventType::cue_error: return "cue_error";
    case EventType::cue_paused: return "cue_paused";
    case EventType::cue_resumed: return "cue_resumed";
    case EventType::cue_devamped: return "cue_devamped";
    case EventType::playhead_moved: return "playhead_moved";
    case EventType::cue_armed: return "cue_armed";
    case EventType::active_list_changed: return "active_list_changed";
    case EventType::active_set_changed: return "active_set_changed";
    case EventType::transport_paused: return "transport_paused";
    case EventType::transport_resumed: return "transport_resumed";
    case EventType::panic: return "panic";
    case EventType::show_edited: return "show_edited";
    case EventType::show_loaded: return "show_loaded";
    case EventType::show_modified_changed: return "show_modified_changed";
    case EventType::bus_level: return "bus_level";
    }
    return "unknown";
}

// Why the playhead moved. Every connected panel receives the same event, so
// without this a client cannot tell an operator's click (which must leave other
// panels' work alone) from the show advancing (which every panel should follow).
enum class PlayheadCause { select, advance };

struct Event {
    EventType type{EventType::cue_started};
    std::string cue_id;
    std::string list_id;
    std::string set_id;      // active_set_changed
    double progress{0.0};
    Ms position{0};  // media position for cue_progress
    int loops_done{0};   // cue_progress: completed loop passes
    int loops_total{1};  // cue_progress: 0 = infinite, 1 = single play
    Ms media_pos{0};     // cue_progress: real playback position (loops jump back)
    std::string message;
    std::string bus_id;      // bus_level
    double volume{1.0};      // bus_level
    bool mute{false};        // bus_level
    bool modified{false};    // show_modified_changed
    PlayheadCause cause{PlayheadCause::select};   // playhead_moved
    Ms time{0};
};

// Thread-safe: the engine thread emits while the bridge subscribes from
// its own thread. emit() snapshots the listeners under the lock and calls
// them outside it, so a listener may subscribe/unsubscribe reentrantly;
// an unsubscribed listener may still see one in-flight event.
class EventBus {
public:
    std::uint64_t subscribe(std::function<void(const Event&)> listener) {
        std::lock_guard<std::mutex> lock(mutex_);
        listeners_.emplace(next_id_, std::move(listener));
        return next_id_++;
    }
    void unsubscribe(std::uint64_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        listeners_.erase(id);
    }
    void emit(const Event& e) {
        std::vector<std::function<void(const Event&)>> snapshot;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot.reserve(listeners_.size());
            for (auto& [id, fn] : listeners_) snapshot.push_back(fn);
        }
        for (auto& fn : snapshot) {
            try {
                fn(e);
            } catch (...) {
                // The show never stops because of an error: a broken
                // listener must not break emission to the rest.
            }
        }
    }

private:
    std::mutex mutex_;
    std::map<std::uint64_t, std::function<void(const Event&)>> listeners_;
    std::uint64_t next_id_{1};
};

}  // namespace spectra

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
    playhead_moved,
    transport_paused,
    transport_resumed,
    panic,
    show_edited,
    show_loaded,
};

struct Event {
    EventType type{EventType::cue_started};
    std::string cue_id;
    std::string list_id;
    double progress{0.0};
    Ms position{0};  // media position for cue_progress
    std::string message;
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

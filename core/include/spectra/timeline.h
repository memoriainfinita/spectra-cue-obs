// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <utility>
#include <vector>

#include <spectra/clock.h>

namespace spectra {

// Deterministic scheduler over an injected clock. All engine timing
// (pre/post-waits, timeline group offsets, panic fade end) goes through here.
// Engine time (now()) stops while paused; wall clock keeps running.
class Timeline {
public:
    explicit Timeline(Clock& clock) : clock_(clock) {}

    // owner tags the entry (the Engine uses the live instance serial);
    // owner 0 = untagged, cannot be suspended.
    std::uint64_t schedule_in(Ms delay, std::function<void()> fn, std::uint64_t owner = 0);
    void cancel(std::uint64_t id);
    void tick();  // runs every action due at engine time now()

    void pause();   // global: freezes engine time itself
    void resume();
    bool paused() const { return paused_; }

    void suspend(std::uint64_t owner);       // per-owner: park entries, keep remaining
    void resume_owner(std::uint64_t owner);  // reschedule parked entries

    Ms now() const;  // engine time = wall time - accumulated paused time

private:
    struct Entry {
        std::function<void()> fn;
        std::uint64_t owner;
    };
    struct Suspended {
        std::uint64_t id;
        std::uint64_t owner;
        Ms remaining;
        std::function<void()> fn;
    };
    Clock& clock_;
    // key: (due engine time, sequence) -> stable order for equal times
    std::map<std::pair<Ms, std::uint64_t>, Entry> queue_;
    std::vector<Suspended> suspended_;
    std::uint64_t next_id_{1};
    bool paused_{false};
    Ms paused_accum_{0};
    Ms pause_started_{0};
};

}  // namespace spectra

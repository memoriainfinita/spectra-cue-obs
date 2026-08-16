// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <cstdint>

// GO, pause, resume and stop for a producer whose cadence belongs to the
// device.
//
// With the device in charge the client keeps asking for frames no matter what:
// pausing is delivering silence, not stopping the flow.
//
// Which is why nothing here re-anchors. The stamp counts frames DELIVERED, and
// the silence of a pause is delivered like everything else, so the stamp tracks
// the wall clock through a pause on its own. Re-anchoring on resume as well
// would count the pause twice. Two counters, not one: frames delivered drive
// the stamp, and the reader's own cursor only advances while sounding -- OBS
// conflates them and re-anchors base_ts in reset_ts(), which is the mistake
// this whole path came from.
class Transport {
public:
    enum class State { Waiting, Playing, Paused };

    // Armed means it waits for a GO. Unarmed is the default and plays from the
    // start, exactly as every take before this one did: without that, nothing
    // measured earlier would be comparable with anything measured after.
    explicit Transport(bool armed) : state_(armed ? State::Waiting : State::Playing) {}

    State state() const { return state_.load(); }
    bool sounding() const { return state_.load() == State::Playing; }
    std::uint64_t go_ns() const { return go_ns_.load(); }
    std::uint64_t anchor() const { return anchor_.load(); }

    void start_at(std::uint64_t now_ns) { anchor_.store(now_ns); }

    // The stamp is the first thing the handler does, before the reader is
    // touched: everything after it is latency being measured.
    std::uint64_t go(std::uint64_t now_ns) {
        go_ns_.store(now_ns);
        if (state_.load() == State::Waiting) anchor_.store(now_ns);
        state_.store(State::Playing);
        return now_ns;
    }

    void pause() {
        if (state_.load() != State::Playing) return;
        state_.store(State::Paused);
    }

    void resume() {
        if (state_.load() != State::Paused) return;
        state_.store(State::Playing);
    }

    void stop() { state_.store(State::Waiting); }

private:
    // Written by the Qt thread that runs the HTTP server and read by the
    // producer thread. That hop is real latency and counts inside the figure.
    std::atomic<State> state_;
    std::atomic<std::uint64_t> go_ns_{0};
    std::atomic<std::uint64_t> anchor_{0};
};

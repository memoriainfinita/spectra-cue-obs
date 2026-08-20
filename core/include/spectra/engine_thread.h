// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

#include <spectra/engine.h>

namespace spectra {

// Runs the Engine on its own thread with the real clock. All access to
// the Engine goes through post(): one input queue, no races (spec §5).
// EventBus listeners fire on this thread — subscribers must hand off
// to their own thread and never block.
class EngineThread {
public:
    EngineThread(CueTypeRegistry& registry, EventBus& bus);
    ~EngineThread();

    void post(std::function<void(Engine&)> cmd);
    void stop();

    // Called once at the end of every pass of the loop, after that pass's
    // commands and its tick. It marks the end of a burst of work: N cues fired
    // by one GO are started inside a single command, and the host releases
    // together what they registered. Nothing else knows where a pass ends.
    void set_after_pass(std::function<void()> fn);

private:
    void run();

    SteadyClock clock_;
    Engine engine_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void(Engine&)>> queue_;
    bool stopping_{false};
    std::function<void()> after_pass_;
    std::thread thread_;
};

}  // namespace spectra

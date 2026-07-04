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

private:
    void run();

    SteadyClock clock_;
    Engine engine_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void(Engine&)>> queue_;
    bool stopping_{false};
    std::thread thread_;
};

}  // namespace spectra

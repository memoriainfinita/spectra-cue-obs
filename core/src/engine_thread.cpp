// SPDX-License-Identifier: GPL-3.0
#include <spectra/engine_thread.h>

namespace spectra {

EngineThread::EngineThread(CueTypeRegistry& registry, EventBus& bus)
    : engine_(clock_, registry, bus) {
    // Callbacks (may fire on an OBS thread) hop onto this thread's queue.
    engine_.set_marshaler([this](std::function<void()> w) {
        post([w = std::move(w)](Engine&) { w(); });
    });
    thread_ = std::thread([this] { run(); });
}

EngineThread::~EngineThread() { stop(); }

void EngineThread::post(std::function<void(Engine&)> cmd) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) return;
        queue_.push_back(std::move(cmd));
    }
    cv_.notify_one();
}

void EngineThread::set_after_pass(std::function<void()> fn) {
    std::lock_guard<std::mutex> lock(mutex_);
    after_pass_ = std::move(fn);
}

void EngineThread::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_one();
    if (thread_.joinable()) thread_.join();
}

void EngineThread::run() {
    using namespace std::chrono_literals;
    auto next_tick = std::chrono::steady_clock::now() + 5ms;
    for (;;) {
        std::deque<std::function<void(Engine&)>> batch;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_until(lock, next_tick, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_) return;
            batch.swap(queue_);
        }
        for (auto& cmd : batch) {
            try {
                cmd(engine_);
            } catch (...) {
                // A broken command must not take down the engine (spec §5).
            }
        }
        // The tick keeps its own deadline instead of following the wakeups: a
        // tick queues work of its own (progress callbacks marshal back here),
        // so waking on a non-empty queue made every tick buy the next one with
        // no wait at all -- measured at ~200 ticks/ms and a whole core per
        // playing cue (s105). Commands still run the moment they arrive.
        auto now = std::chrono::steady_clock::now();
        if (now >= next_tick) {
            next_tick = now + 5ms;
            engine_.tick();
        }
        std::function<void()> after;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            after = after_pass_;
        }
        if (after) {
            try {
                after();
            } catch (...) {
                // Same rule as a command: the loop outlives what it calls.
            }
        }
    }
}

}  // namespace spectra

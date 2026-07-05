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
    for (;;) {
        std::deque<std::function<void(Engine&)>> batch;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, 5ms, [this] { return stopping_ || !queue_.empty(); });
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
        engine_.tick();
    }
}

}  // namespace spectra

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

#include <spectra/events.h>

namespace spectra { struct Show; }

namespace spectra::host {

struct CueRef {
    bool found = false;
    std::string number;
    std::string name;
};

// Subscribes to the EventBus and writes events as JSONL to `path`, one file
// per plugin session. Enrichment (cue number/name) uses a cached index
// refreshed on the engine thread via `poster`. All disk I/O happens on an
// owned writer thread; the engine thread never blocks (engine_thread.h:15-16).
class EventLogger {
public:
    using Poster = std::function<void(std::function<void(const spectra::Show&)>)>;

    EventLogger(spectra::EventBus& bus, std::filesystem::path path,
                Poster poster = {});
    ~EventLogger();

    EventLogger(const EventLogger&) = delete;
    EventLogger& operator=(const EventLogger&) = delete;

    // Unsubscribe from the bus. Idempotent. Must be called BEFORE the engine
    // thread joins (like BridgeServer::shutdown), so no in-flight event reaches
    // a half-destroyed logger; the object itself (queue, file, writer) stays
    // alive until the destructor, which runs AFTER the engine join.
    void shutdown();

    bool active() const { return active_; }

    // Rebuilds the id -> CueRef index from `show`. Called on the engine thread
    // (via the poster) in production; called directly in tests.
    void refresh_index(const spectra::Show& show);

private:
    void on_event(const spectra::Event& e);   // engine thread
    void writer_loop();                        // writer thread
    void enqueue(std::string line);            // engine thread -> queue

    spectra::EventBus& bus_;
    std::uint64_t subscription_ = 0;
    Poster poster_;

    std::ofstream file_;
    bool active_ = false;

    // Engine-thread-only state (no mutex).
    std::unordered_map<std::string, CueRef> index_;
    std::int64_t t0_ms_ = 0;

    // Shared queue (engine thread -> writer thread).
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<std::string> queue_;
    bool stopping_ = false;
    std::thread writer_;
};

}  // namespace spectra::host

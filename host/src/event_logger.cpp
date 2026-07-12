// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/event_logger.h>

#include <chrono>

#include <nlohmann/json.hpp>

namespace spectra::host {

namespace {
std::int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(
               system_clock::now().time_since_epoch()).count();
}
}  // namespace

EventLogger::EventLogger(spectra::EventBus& bus, std::filesystem::path path,
                         Poster poster)
    : bus_(bus), poster_(std::move(poster)) {
    file_.open(path, std::ios::out | std::ios::app);
    if (!file_.is_open()) {
        active_ = false;
        return;  // no-op: do not subscribe, do not start the writer.
    }
    active_ = true;
    t0_ms_ = now_ms();
    writer_ = std::thread([this] { writer_loop(); });
    subscription_ = bus_.subscribe([this](const spectra::Event& e) { on_event(e); });
}

void EventLogger::shutdown() {
    if (subscription_) { bus_.unsubscribe(subscription_); subscription_ = 0; }
}

EventLogger::~EventLogger() {
    shutdown();  // idempotent: safe whether or not shutdown() was already called
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        stopping_ = true;
    }
    queue_cv_.notify_all();
    if (writer_.joinable()) writer_.join();
    if (file_.is_open()) file_.close();
}

void EventLogger::enqueue(std::string line) {
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        queue_.push_back(std::move(line));
    }
    queue_cv_.notify_one();
}

void EventLogger::writer_loop() {
    for (;;) {
        std::deque<std::string> batch;
        {
            std::unique_lock<std::mutex> lk(queue_mutex_);
            queue_cv_.wait(lk, [this] { return stopping_ || !queue_.empty(); });
            batch.swap(queue_);
            if (batch.empty() && stopping_) return;
        }
        for (auto& line : batch) file_ << line << '\n';
        file_.flush();
    }
}

void EventLogger::refresh_index(const spectra::Show& /*show*/) {
    // Filled in Task 3.
}

void EventLogger::on_event(const spectra::Event& e) {
    using spectra::EventType;
    if (e.type == EventType::cue_progress || e.type == EventType::bus_level)
        return;  // per-tick spam

    // Runs on the engine thread inside emit(): must never throw (diseno.md §5).
    try {
        const std::int64_t t = now_ms();
        if (e.type == EventType::show_loaded) {
            t0_ms_ = t;
            if (poster_) poster_([this](const spectra::Show& s) { refresh_index(s); });
        } else if (e.type == EventType::show_edited) {
            if (poster_) poster_([this](const spectra::Show& s) { refresh_index(s); });
        }

        nlohmann::json j;
        j["t"] = t;
        j["rel"] = t - t0_ms_;
        j["ev"] = spectra::event_type_name(e.type);
        if (!e.message.empty()) j["msg"] = e.message;
        // cue / name added in Task 3.

        // error_handler_t::replace: invalid UTF-8 in a cue name / error message
        // is substituted, not thrown (dump() would otherwise throw type_error).
        enqueue(j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    } catch (...) {
        // Never let the logger take down the engine thread.
    }
}

}  // namespace spectra::host

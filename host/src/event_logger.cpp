// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/event_logger.h>

#include <chrono>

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

void EventLogger::on_event(const spectra::Event& /*e*/) {
    // Filled in Task 2.
}

}  // namespace spectra::host

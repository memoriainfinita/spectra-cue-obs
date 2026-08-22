// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/prefetch_pool.h>

#include <algorithm>
#include <chrono>

namespace spectra::host {

PrefetchPool::~PrefetchPool() { stop(); }

void PrefetchPool::add(AudioReader* r) {
    if (!r) return;
    std::lock_guard<std::mutex> lock(mx_);
    if (std::find(readers_.begin(), readers_.end(), r) == readers_.end()) readers_.push_back(r);
}

void PrefetchPool::remove(AudioReader* r) {
    // Waits for the turn in flight before unregistering: the caller goes on to
    // destroy the reader, and this thread may be inside it.
    std::lock_guard<std::mutex> io(io_mx_);
    std::lock_guard<std::mutex> lock(mx_);
    readers_.erase(std::remove(readers_.begin(), readers_.end(), r), readers_.end());
}

AudioReader* PrefetchPool::pick() const {
    std::lock_guard<std::mutex> lock(mx_);
    AudioReader* worst = nullptr;
    double worst_ratio = 0.5;   // above half is comfortable and not worth a read
    for (AudioReader* r : readers_) {
        // An unprimed reader is the most urgent thing there is: it is playing
        // silence right now. A wrap of a streaming region leaves one behind.
        if (!r->primed()) return r;
        if (!r->needs_refill()) continue;
        const std::size_t cap = r->ring_capacity();
        if (cap == 0) continue;
        const double ratio = static_cast<double>(r->ring_ahead()) / static_cast<double>(cap);
        if (ratio < worst_ratio) {
            worst_ratio = ratio;
            worst = r;
        }
    }
    return worst;
}

std::size_t PrefetchPool::run_once() {
    // The pick and the read it leads to are one turn. Taken together, because
    // between the two the reader could be repositioned by the engine and the
    // read would then land on a source someone else is seeking.
    std::lock_guard<std::mutex> io(io_mx_);
    AudioReader* r = pick();
    if (!r) return 0;
    // Bringing a reader back is this thread's job: priming is I/O and the clock
    // may not do it.
    if (!r->primed()) return r->prime() ? r->ring_fill() : 0;
    return r->refill();
}

void PrefetchPool::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] {
        while (running_.load()) {
            if (run_once() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
}

void PrefetchPool::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
}

}   // namespace spectra::host

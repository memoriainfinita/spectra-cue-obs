// SPDX-License-Identifier: GPL-3.0
#include <spectra/timeline.h>

#include <vector>

namespace spectra {

Ms Timeline::now() const {
    if (paused_) return pause_started_ - paused_accum_;
    return clock_.now() - paused_accum_;
}

std::uint64_t Timeline::schedule_in(Ms delay, std::function<void()> fn, std::uint64_t owner) {
    std::uint64_t id = next_id_++;
    queue_.emplace(std::make_pair(now() + delay, id), Entry{std::move(fn), owner});
    return id;
}

void Timeline::cancel(std::uint64_t id) {
    for (auto it = queue_.begin(); it != queue_.end(); ++it) {
        if (it->first.second == id) {
            queue_.erase(it);
            return;
        }
    }
    for (auto it = suspended_.begin(); it != suspended_.end(); ++it) {
        if (it->id == id) {
            suspended_.erase(it);
            return;
        }
    }
}

void Timeline::tick() {
    if (paused_) return;
    // Re-read the queue each iteration: actions may schedule or cancel.
    while (!queue_.empty()) {
        auto it = queue_.begin();
        if (it->first.first > now()) break;
        auto fn = std::move(it->second.fn);
        queue_.erase(it);
        fn();
    }
}

void Timeline::suspend(std::uint64_t owner) {
    if (owner == 0) return;
    for (auto it = queue_.begin(); it != queue_.end();) {
        if (it->second.owner == owner) {
            Ms remaining = it->first.first - now();
            if (remaining < Ms{0}) remaining = Ms{0};
            suspended_.push_back({it->first.second, owner, remaining, std::move(it->second.fn)});
            it = queue_.erase(it);
        } else {
            ++it;
        }
    }
}

void Timeline::resume_owner(std::uint64_t owner) {
    for (auto it = suspended_.begin(); it != suspended_.end();) {
        if (it->owner == owner) {
            queue_.emplace(std::make_pair(now() + it->remaining, it->id),
                           Entry{std::move(it->fn), owner});
            it = suspended_.erase(it);
        } else {
            ++it;
        }
    }
}

void Timeline::pause() {
    if (paused_) return;
    pause_started_ = clock_.now();
    paused_ = true;
}

void Timeline::resume() {
    if (!paused_) return;
    paused_accum_ += clock_.now() - pause_started_;
    paused_ = false;
}

}  // namespace spectra

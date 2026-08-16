// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <deque>
#include <map>
#include <mutex>

// F1's mixer: a copy of the product's on_member_audio
// (host/src/real_obs_backend.cpp:563-641), lifted so it can be tested without
// libobs.
//
// Fidelity is the requirement here, not quality. The two behaviours this
// reproduces are the point of the measurement: consuming min(frames,
// ring.size()) displaces a member that falls behind, and the one-second cap
// drops the oldest samples of a member that runs ahead. Both are invisible today
// because every member is an ffmpeg_source riding the same OBS audio clock.
class PushMixer {
public:
    explicit PushMixer(std::size_t rate) : rate_(rate) {}

    void add_member(int id) {
        std::lock_guard<std::mutex> lk(mx_);
        rings_[id];
    }

    // One member thread per ring calls push while the clock thread calls mix, so
    // the ring work is guarded. The lock never spans the caller's
    // obs_source_output_audio: same rule the product's mixer states above
    // destroy_bus -- build the mix under the lock, release it, then call libobs.
    void push(int id, const float* in, std::size_t n) {
        std::lock_guard<std::mutex> lk(mx_);
        auto& ring = rings_[id];
        for (std::size_t i = 0; i < n; ++i) ring.push_back(in[i]);
        while (ring.size() > rate_) ring.pop_front();   // real_obs_backend.cpp:592
    }

    void mix(int clock_id, const float* clock_in, std::size_t frames, float* out) {
        std::lock_guard<std::mutex> lk(mx_);
        for (std::size_t i = 0; i < frames; ++i) out[i] = clock_in[i];
        for (auto& [id, ring] : rings_) {
            if (id == clock_id) continue;   // the clock feeds from its own block
            const std::size_t n = ring.size() < frames ? ring.size() : frames;
            for (std::size_t i = 0; i < n; ++i) {
                out[i] += ring.front();
                ring.pop_front();
            }
        }
    }

    std::size_t ring_size(int id) const {
        std::lock_guard<std::mutex> lk(mx_);
        auto it = rings_.find(id);
        return it == rings_.end() ? 0 : it->second.size();
    }

private:
    mutable std::mutex mx_;
    std::size_t rate_;
    std::map<int, std::deque<float>> rings_;
};

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include <spectra_host/audio_reader.h>

namespace spectra::host {

// One thread refills every streaming reader, because a disk is one device. The
// pull mixer exists so that no cue owns a thread; a thread per reader would put
// them back and make them compete for the same head.
//
// The mutex here is taken by add, remove and the prefetch thread. The clock
// thread never touches this class.
class PrefetchPool {
public:
    ~PrefetchPool();

    void add(AudioReader* r);
    void remove(AudioReader* r);

    // The registered reader holding the least ahead of its playhead, below half
    // a ring. Null when every reader is comfortable or none can be refilled.
    AudioReader* pick() const;
    // Picks and refills. Returns what it stored, so a test can drive the pool
    // without a thread.
    std::size_t run_once();

    void start();
    void stop();

private:
    mutable std::mutex mx_;
    std::vector<AudioReader*> readers_;
    std::thread thread_;
    std::atomic<bool> running_{false};
};

}   // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_faults.h>

namespace spectra::host {

void FaultCollector::push_closed(void* voice, std::uint64_t first, std::uint64_t blocks) {
    const std::size_t i = closed_w_.fetch_add(1, std::memory_order_relaxed) % kClosed;
    Closed& c = closed_[i];
    c.voice.store(voice, std::memory_order_relaxed);
    c.first.store(first, std::memory_order_relaxed);
    c.blocks.store(blocks, std::memory_order_relaxed);
    c.consumed.store(false, std::memory_order_release);
}

void FaultCollector::note_underrun(void* voice, std::uint64_t block) {
    for (Slot& s : slots_) {
        if (!s.open.load(std::memory_order_acquire)) continue;
        if (s.voice.load(std::memory_order_relaxed) != voice) continue;
        const std::uint64_t last = s.last.load(std::memory_order_relaxed);
        if (block == last + 1) {
            s.last.store(block, std::memory_order_release);
            return;
        }
        // A gap. The stretch that ended is a defect of its own length.
        push_closed(voice, s.first.load(std::memory_order_relaxed), last -
                    s.first.load(std::memory_order_relaxed) + 1);
        s.first.store(block, std::memory_order_relaxed);
        s.last.store(block, std::memory_order_relaxed);
        s.reported.store(false, std::memory_order_release);
        return;
    }
    for (Slot& s : slots_) {
        if (s.open.load(std::memory_order_acquire)) continue;
        s.voice.store(voice, std::memory_order_relaxed);
        s.first.store(block, std::memory_order_relaxed);
        s.last.store(block, std::memory_order_relaxed);
        s.reported.store(false, std::memory_order_relaxed);
        s.open.store(true, std::memory_order_release);
        return;
    }
    // Every slot is busy. Dropping the report is better than growing a buffer
    // on the clock thread, and 64 voices underrunning at once is one defect.
}

void FaultCollector::close_open_runs(std::uint64_t block) {
    for (Slot& s : slots_) {
        if (!s.open.load(std::memory_order_acquire)) continue;
        const std::uint64_t last = s.last.load(std::memory_order_relaxed);
        if (last >= block) continue;
        const std::uint64_t first = s.first.load(std::memory_order_relaxed);
        push_closed(s.voice.load(std::memory_order_relaxed), first, last - first + 1);
        s.open.store(false, std::memory_order_release);
    }
}

std::vector<UnderrunRun> FaultCollector::collect(void* voice, bool any) {
    std::vector<UnderrunRun> out;
    for (Closed& c : closed_) {
        if (c.consumed.load(std::memory_order_acquire)) continue;
        void* v = c.voice.load(std::memory_order_relaxed);
        if (!any && v != voice) continue;
        out.push_back(UnderrunRun{v, c.first.load(std::memory_order_relaxed),
                                  c.blocks.load(std::memory_order_relaxed)});
        c.consumed.store(true, std::memory_order_release);
    }
    for (Slot& s : slots_) {
        if (!s.open.load(std::memory_order_acquire)) continue;
        if (s.reported.load(std::memory_order_acquire)) continue;
        void* v = s.voice.load(std::memory_order_relaxed);
        if (!any && v != voice) continue;
        const std::uint64_t first = s.first.load(std::memory_order_relaxed);
        const std::uint64_t last = s.last.load(std::memory_order_relaxed);
        out.push_back(UnderrunRun{v, first, last - first + 1});
        s.reported.store(true, std::memory_order_release);
    }
    return out;
}

std::vector<UnderrunRun> FaultCollector::drain() { return collect(nullptr, true); }

std::vector<UnderrunRun> FaultCollector::drain_for(void* voice) {
    return collect(voice, false);
}

}   // namespace spectra::host

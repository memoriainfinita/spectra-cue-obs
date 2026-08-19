// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace spectra::host {

// One contiguous stretch of blocks a voice could not fill.
struct UnderrunRun {
    void* voice{nullptr};
    std::uint64_t first_block{0};
    std::uint64_t blocks{0};
};

// One entry per run, never one per block: a sustained underrun is 47 blocks a
// second, and a defect that floods the log hides every other one.
//
// note_underrun runs on the clock thread and allocates nothing; drain runs on
// the engine thread. Everything shared between them is an atomic in a fixed
// array, so neither waits on the other.
class FaultCollector {
public:
    void note_underrun(void* voice, std::uint64_t block);
    // Ends every run that did not continue at `block`. Called once per block by
    // the clock, after the voices have been pulled.
    void close_open_runs(std::uint64_t block);

    // Runs not handed out yet. A run still in progress is reported once, with
    // the length it has so far, and again when it closes with its final length.
    std::vector<UnderrunRun> drain();
    // The same, restricted to one voice, so two cues do not consume each
    // other's reports.
    std::vector<UnderrunRun> drain_for(void* voice);

private:
    static constexpr std::size_t kSlots = 64;
    static constexpr std::size_t kClosed = 256;

    struct Slot {
        std::atomic<void*> voice{nullptr};
        std::atomic<std::uint64_t> first{0};
        std::atomic<std::uint64_t> last{0};
        std::atomic<bool> open{false};
        std::atomic<bool> reported{false};
    };
    struct Closed {
        std::atomic<void*> voice{nullptr};
        std::atomic<std::uint64_t> first{0};
        std::atomic<std::uint64_t> blocks{0};
        std::atomic<bool> consumed{true};
    };

    void push_closed(void* voice, std::uint64_t first, std::uint64_t blocks);
    std::vector<UnderrunRun> collect(void* voice, bool any);

    Slot slots_[kSlots];
    Closed closed_[kClosed];
    std::atomic<std::size_t> closed_w_{0};
};

}   // namespace spectra::host

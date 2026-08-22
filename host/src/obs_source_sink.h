// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

#include <obs.h>

#include <spectra_host/bus_sink.h>
#include <spectra_host/derivation_tap.h>

namespace spectra::host {

// One bus's way out of the engine. It applies the bus balance and hands the
// block to libobs; nothing above it knows obs_source_output_audio exists.
//
// The balance is read per block from an atomic the engine thread writes, which
// is the same arrangement the capture callback used.
class ObsSourceSink : public BusSink {
public:
    ObsSourceSink(obs_source_t* bus, std::uint32_t rate, std::size_t channels,
                  std::atomic<float>* balance, DerivationTap* tap);

    void emit_block(const float* const* data, std::size_t frames,
                    std::uint64_t timestamp_ns) override;

    // Samples leaving this bus outside [-1, 1], and the largest magnitude seen.
    // The mix of N cues is where a sum can exceed full scale; one cue at unity
    // cannot, whatever its channel count. Counted rather than clamped here: the
    // clamp downstream would hide it, and a bus that clips is a fact about the
    // show, to be reported and not repaired in silence.
    std::uint64_t clipped() const { return clipped_.load(std::memory_order_relaxed); }
    float peak() const { return peak_.load(std::memory_order_relaxed); }

    // How far ahead of the wall clock each block is stamped, in nanoseconds,
    // signed: negative means the stamp is already in the past when libobs is
    // handed the block. The stamps are an anchor plus a block number and never
    // look at the clock again, so whatever this drifts to is a distance the
    // audio carries against everything OBS times by the wall clock -- its
    // picture included. Written on the clock thread, read when the bus goes.
    struct Lead {
        std::int64_t min_ns{0};
        std::int64_t max_ns{0};
        std::int64_t last_ns{0};
        std::uint64_t blocks{0};
        // Which block the worst reading came from, counted on this bus. The
        // offset is fixed at the start and the same for every block, so what is
        // left in the minimum is the scheduler; whether that lands while the
        // show is opening or once it runs is a different problem each way, and
        // the value alone does not say.
        std::uint64_t min_block{0};
    };
    Lead lead() const {
        return {lead_min_.load(std::memory_order_relaxed),
                lead_max_.load(std::memory_order_relaxed),
                lead_last_.load(std::memory_order_relaxed),
                lead_blocks_.load(std::memory_order_relaxed),
                lead_min_block_.load(std::memory_order_relaxed)};
    }

private:
    obs_source_t* bus_{nullptr};
    std::uint32_t rate_{48000};
    std::size_t channels_{2};
    std::atomic<float>* balance_{nullptr};
    DerivationTap* tap_{nullptr};
    // Balance has to be applied to something writable, and the accumulator the
    // clock hands over is not ours. Sized once, never on the clock thread.
    std::vector<float> scratch_[MAX_AUDIO_CHANNELS];
    std::vector<const float*> planes_;
    // Written on the clock thread, read on the engine thread when the bus goes.
    std::atomic<std::uint64_t> clipped_{0};
    std::atomic<float> peak_{0.0f};
    std::atomic<std::int64_t> lead_min_{0};
    std::atomic<std::int64_t> lead_max_{0};
    std::atomic<std::int64_t> lead_last_{0};
    std::atomic<std::uint64_t> lead_blocks_{0};
    std::atomic<std::uint64_t> lead_min_block_{0};
};

}   // namespace spectra::host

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
};

}   // namespace spectra::host

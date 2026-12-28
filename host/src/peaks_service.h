// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include <spectra_host/audio_source.h>

namespace spectra::host {

// One column of the drawn waveform.
struct PeakBin {
    float min{0.0f};
    float max{0.0f};
};

// The waveform comes off the same reader the cue will play, so a transient sits
// at the same index in the drawing and in the delivery. A second decoder, in the
// browser, could not promise that.
//
// The whole file, from its start. `channel` selects which plane is measured.
std::vector<PeakBin> compute_peaks(AudioSource& src, std::size_t bins, std::size_t channel);

// The same over one span of the file, which is what a zoomed view asks for.
// `channel` below zero, or past what the file has, measures the average of every
// channel. `to` past the end is clamped to it; at or below `from`, no bins.
std::vector<PeakBin> compute_peaks_range(AudioSource& src, std::int64_t from, std::int64_t to,
                                         std::size_t bins, int channel);

}   // namespace spectra::host

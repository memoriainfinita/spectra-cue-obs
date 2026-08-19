// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <vector>

#include <spectra_host/audio_source.h>

namespace spectra::host {

// One column of the drawn waveform.
struct PeakBin {
    float min{0.0f};
    float max{0.0f};
};

// The waveform comes off the same reader the cue will play, so a transient sits
// at the same index in the drawing and in the delivery. Two decoders — one in
// the browser, one here — cannot promise that; one can.
//
// Reads the source from wherever it is positioned to the end. `channel` selects
// which plane is measured.
std::vector<PeakBin> compute_peaks(AudioSource& src, std::size_t bins, std::size_t channel);

}   // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <vector>

#include <spectra/clock.h>   // spectra::Ms

namespace spectra::host {

// One automation point: a 0..1 volume multiplier at an absolute file position.
struct EnvPoint {
    spectra::Ms pos{0};
    double level{1.0};
};

// Evaluate the volume multiplier at file position `pos`. Points are assumed
// sorted by pos ascending. Empty -> 1.0. Before the first / after the last
// point holds that end point's level. Two points sharing a pos: the later one
// wins for the segment after them. Result clamped to [0,1].
double envelope_gain(const std::vector<EnvPoint>& pts, spectra::Ms pos);

}  // namespace spectra::host

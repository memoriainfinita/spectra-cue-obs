// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <vector>

#include <spectra/clock.h>   // spectra::Ms

namespace spectra::host {

// One automation point: a value at an absolute file position. Meaning of value
// depends on the lane target (volume 0..1, pan -1..+1).
struct EnvPoint {
    spectra::Ms pos{0};
    double value{1.0};
};

// Linear interpolation over sorted points. Requires at least one point. Before
// the first / after the last point holds that end point's value. Two points at
// the same pos: the later one wins for the segment after them. No clamping.
double envelope_interp(const std::vector<EnvPoint>& pts, spectra::Ms pos);

// Volume multiplier at file position `pos`. Empty -> 1.0; otherwise
// envelope_interp clamped to [0,1].
double envelope_gain(const std::vector<EnvPoint>& pts, spectra::Ms pos);

}  // namespace spectra::host

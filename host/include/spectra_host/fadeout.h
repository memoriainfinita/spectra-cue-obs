// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <algorithm>

#include <spectra/curve.h>

namespace spectra::host {

// Auto fade-out multiplier. `remaining` and `window` share a unit (file-ms or
// engine-ms). window <= 0 -> 1.0 (no fade). Returns 1.0 before the window
// (remaining >= window), ramps 1 -> 0 across it via the fade curve (identical
// to a FadeRamp from 1 to 0), and 0.0 at/after the anchor (remaining <= 0).
inline double fadeout_gain(long long remaining, long long window,
                           const spectra::Curve& curve) {
    if (window <= 0) return 1.0;
    double t = static_cast<double>(window - remaining) / static_cast<double>(window);
    t = std::clamp(t, 0.0, 1.0);
    return 1.0 - spectra::curve_value(curve, t);
}

}  // namespace spectra::host

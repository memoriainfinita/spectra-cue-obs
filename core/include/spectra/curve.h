// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <utility>
#include <vector>

namespace spectra {

// Fade curve. curve_value maps normalized time t [0,1] to normalized
// progress [0,1]. Custom curves are editable control points (spec §1b).
struct Curve {
    enum class Shape { linear, ease_in, ease_out, s_curve, custom };
    Shape shape{Shape::linear};
    std::vector<std::pair<double, double>> points;  // (t, value), sorted by t; custom only
};

double curve_value(const Curve& c, double t);

}  // namespace spectra

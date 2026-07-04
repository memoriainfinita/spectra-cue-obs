// SPDX-License-Identifier: GPL-3.0
#include <spectra/curve.h>

#include <algorithm>

namespace spectra {

double curve_value(const Curve& c, double t) {
    t = std::clamp(t, 0.0, 1.0);
    switch (c.shape) {
    case Curve::Shape::linear:
        return t;
    case Curve::Shape::ease_in:
        return t * t;
    case Curve::Shape::ease_out:
        return 1.0 - (1.0 - t) * (1.0 - t);
    case Curve::Shape::s_curve:
        return t * t * (3.0 - 2.0 * t);  // smoothstep
    case Curve::Shape::custom: {
        if (c.points.empty()) return t;
        if (t <= c.points.front().first) return c.points.front().second;
        for (size_t i = 1; i < c.points.size(); ++i) {
            if (t <= c.points[i].first) {
                auto [t0, v0] = c.points[i - 1];
                auto [t1, v1] = c.points[i];
                if (t1 == t0) return v1;
                double f = (t - t0) / (t1 - t0);
                return v0 + f * (v1 - v0);
            }
        }
        return c.points.back().second;
    }
    }
    return t;
}

}  // namespace spectra

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <algorithm>

#include <spectra/clock.h>
#include <spectra/curve.h>

namespace spectra::host {

// Pure interpolation over engine time. Shared by volume (audio, video) and
// opacity (video, image) fades. Freezes across a pause: the owner skips
// advance() while paused and calls reseat() on resume so the gap is dropped.
class FadeRamp {
public:
    void arm(double from, double to, const spectra::Curve& curve, spectra::Ms duration) {
        active_ = true; from_ = from; to_ = to; curve_ = curve; duration_ = duration;
        elapsed_ = spectra::Ms{0}; have_last_ = false; current_ = from;
    }
    bool active() const { return active_; }
    double value() const { return current_; }
    void reseat() { have_last_ = false; }

    double advance(spectra::Ms now) {
        if (!active_) return current_;
        if (!have_last_) { last_ = now; have_last_ = true; }
        spectra::Ms delta = now - last_;
        last_ = now;
        if (delta < spectra::Ms{0}) delta = spectra::Ms{0};
        elapsed_ += delta;
        double t = duration_.count() > 0
                       ? std::min(1.0, static_cast<double>(elapsed_.count()) /
                                           static_cast<double>(duration_.count()))
                       : 1.0;
        current_ = from_ + (to_ - from_) * spectra::curve_value(curve_, t);
        if (t >= 1.0) active_ = false;
        return current_;
    }

private:
    bool active_{false};
    bool have_last_{false};
    spectra::Ms last_{0};
    spectra::Ms elapsed_{0};
    spectra::Ms duration_{0};
    double from_{0.0}, to_{0.0}, current_{0.0};
    spectra::Curve curve_{};
};

}  // namespace spectra::host

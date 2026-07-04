// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/clock.h>

class SimulatedClock : public spectra::Clock {
public:
    spectra::Ms now() const override { return t_; }
    void advance(spectra::Ms d) { t_ += d; }

private:
    spectra::Ms t_{0};
};

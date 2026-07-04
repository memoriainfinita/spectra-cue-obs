// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <chrono>

namespace spectra {

using Ms = std::chrono::milliseconds;

class Clock {
public:
    virtual ~Clock() = default;
    virtual Ms now() const = 0;
};

class SteadyClock : public Clock {
public:
    Ms now() const override {
        return std::chrono::duration_cast<Ms>(std::chrono::steady_clock::now().time_since_epoch());
    }
};

}  // namespace spectra

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>

namespace spectra::host {

// Per-channel gain of one bus member: its send gain with the source's own pan
// folded in. Split out of the capture callback so the arithmetic can be tested
// without libobs, the same way c1_tap_from_env is.
//
// balance_native is what libobs stores: 0..1 with 0.5 centred. Panning
// attenuates the opposite side and never boosts the near one, so a hard pan
// cannot clip what was already at full scale.
inline float member_channel_gain(float gain, float balance_native, std::size_t ch) {
    const float bal = balance_native * 2.0f - 1.0f;
    if (ch == 0) return gain * (bal > 0.0f ? 1.0f - bal : 1.0f);
    if (ch == 1) return gain * (bal < 0.0f ? 1.0f + bal : 1.0f);
    return gain;
}

}   // namespace spectra::host

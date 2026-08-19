// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>

#include <spectra/clock.h>   // spectra::Ms

namespace spectra::host {

// The one conversion between file milliseconds and sample indices. The reader,
// the peaks service and the duration calculation all go through here: two
// independent roundings drift by a sample, which is invisible until measured.
// Truncation keeps a mark inside its region rather than one sample past.
inline std::int64_t samples_from_ms(spectra::Ms t, std::uint32_t rate) {
    return static_cast<std::int64_t>(t.count()) * static_cast<std::int64_t>(rate) / 1000;
}

inline spectra::Ms ms_from_samples(std::int64_t n, std::uint32_t rate) {
    if (rate == 0) return spectra::Ms{0};
    return spectra::Ms{n * 1000 / static_cast<std::int64_t>(rate)};
}

}   // namespace spectra::host

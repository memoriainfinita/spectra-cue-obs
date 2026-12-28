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

// The same pair for material read at a speed other than 1, where an index counts
// the samples delivered: at 2x the file's second 2 is the delivery's second 1.
inline std::int64_t samples_from_ms(spectra::Ms t, std::uint32_t rate, double speed) {
    if (speed == 1.0 || speed <= 0.0) return samples_from_ms(t, rate);
    return static_cast<std::int64_t>(static_cast<double>(samples_from_ms(t, rate)) / speed);
}

inline spectra::Ms ms_from_samples(std::int64_t n, std::uint32_t rate, double speed) {
    if (speed == 1.0 || speed <= 0.0) return ms_from_samples(n, rate);
    return ms_from_samples(static_cast<std::int64_t>(static_cast<double>(n) * speed), rate);
}

// Playing time and file time, for a cue at a speed.
inline spectra::Ms file_from_play(spectra::Ms t, double speed) {
    if (speed == 1.0 || speed <= 0.0) return t;
    return spectra::Ms{static_cast<long long>(static_cast<double>(t.count()) * speed)};
}

inline spectra::Ms play_from_file(spectra::Ms t, double speed) {
    if (speed == 1.0 || speed <= 0.0) return t;
    return spectra::Ms{static_cast<long long>(static_cast<double>(t.count()) / speed)};
}

}   // namespace spectra::host

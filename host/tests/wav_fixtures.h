// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <filesystem>

namespace spectra::host {

// Writes a 16-bit PCM wav whose sample i holds (i % 32768)/32768 in every
// channel, so a test can name the exact sample it expects instead of only that
// audio arrived. The modulo is not decoration: a plain ramp leaves int16 range
// at sample 32768, and every assertion above that index would be reading a
// wrapped value while claiming to read the ramp.
std::filesystem::path write_ramp_wav(std::uint32_t rate, std::uint16_t channels,
                                     std::int64_t frames);

// Silence with one full-scale sample at `spike_at`, for asserting that a
// transient lands on the same index in the peaks and in the delivery. Silence
// rather than a ramp so the loudest bin is the spike's and nothing else.
std::filesystem::path write_silence_wav_with_spike(std::uint32_t rate, std::uint16_t channels,
                                                   std::int64_t frames, std::int64_t spike_at);

}   // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>

namespace spectra::host {

// Decoded, resampled audio in mix format, positioned by exact sample index.
// Split from AudioReader so the ring and region logic stay testable without
// linking FFmpeg: the test target links only spectra-core.
class AudioSource {
public:
    virtual ~AudioSource() = default;
    virtual std::uint32_t rate() const = 0;
    virtual std::size_t channels() const = 0;
    virtual std::int64_t length() const = 0;          // samples; -1 when unknown
    virtual bool seek(std::int64_t index) = 0;        // exact, whatever the container
    // Returns frames produced. A short read means the source is exhausted.
    virtual std::size_t read(std::size_t frames, float* const* out) = 0;
    // Varispeed. Not pure: a source that cannot resample ignores it rather than
    // forcing every implementation to carry a method it cannot honour. The
    // playback calls it unconditionally, which is what keeps the FFmpeg header
    // out of a file the offline suite compiles without FFmpeg.
    virtual void set_rate(double rate) { (void)rate; }
};

}   // namespace spectra::host

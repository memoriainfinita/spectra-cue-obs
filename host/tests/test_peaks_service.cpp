// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <ffmpeg_audio_source.h>
#include <peaks_service.h>
#include <wav_fixtures.h>

#include <vector>

using namespace spectra::host;

TEST_CASE("peaks come from the same samples the reader plays") {
    // The invariant: a transient sits in the same index in the drawing and in
    // the delivery. Two decoders cannot promise that; one can.
    auto path = write_silence_wav_with_spike(48000, 2, 48000, /*spike_at=*/24000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    auto bins = compute_peaks(*s, 100, 0);
    REQUIRE(bins.size() == 100);
    // 24000 of 48000 samples over 100 bins is bin 50.
    std::size_t loudest = 0;
    for (std::size_t i = 1; i < bins.size(); ++i)
        if (bins[i].max > bins[loudest].max) loudest = i;
    REQUIRE(loudest == 50);

    auto s2 = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s2->seek(24000));
    std::vector<float> l(1), r(1);
    float* out[2] = {l.data(), r.data()};
    s2->read(1, out);
    REQUIRE(l[0] == Catch::Approx(1.0f).margin(0.01));
}

TEST_CASE("every bin of a silent file is silent") {
    auto path = write_silence_wav_with_spike(48000, 2, 4800, /*spike_at=*/-1);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    auto bins = compute_peaks(*s, 40, 0);
    REQUIRE(bins.size() == 40);
    for (const PeakBin& b : bins) {
        REQUIRE(b.min == Catch::Approx(0.0f).margin(1e-6));
        REQUIRE(b.max == Catch::Approx(0.0f).margin(1e-6));
    }
}

TEST_CASE("the last bin is not left empty by a rounding") {
    // A bin index taken from a running counter drops the tail; taken from the
    // absolute sample index it does not.
    auto path = write_silence_wav_with_spike(48000, 2, 10007, /*spike_at=*/10006);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    auto bins = compute_peaks(*s, 7, 0);
    REQUIRE(bins.size() == 7);
    REQUIRE(bins[6].max > 0.5f);
}

TEST_CASE("a range of the file is drawn at the requested width") {
    // What a zoomed view asks for: the same numbering, a narrower window.
    auto path = write_silence_wav_with_spike(48000, 2, 48000, /*spike_at=*/30000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    auto bins = compute_peaks_range(*s, 24000, 36000, 12, 0);
    REQUIRE(bins.size() == 12);
    // 30000 sits halfway through the window: bin 6 of 12.
    std::size_t loudest = 0;
    for (std::size_t i = 1; i < bins.size(); ++i)
        if (bins[i].max > bins[loudest].max) loudest = i;
    REQUIRE(loudest == 6);
}

TEST_CASE("a negative channel measures the average of every channel") {
    auto path = write_ramp_wav(48000, 2, 4800);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    auto mixed = compute_peaks_range(*s, 0, 4800, 10, -1);
    REQUIRE(mixed.size() == 10);
    auto s2 = FfmpegAudioSource::open(path.string(), 48000, 2);
    auto left = compute_peaks_range(*s2, 0, 4800, 10, 0);
    // Both channels carry the same ramp, so their average is that ramp.
    REQUIRE(mixed[5].max == Catch::Approx(left[5].max));
}

TEST_CASE("a range past the end is clamped instead of read off the end") {
    auto path = write_ramp_wav(48000, 2, 4800);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    auto bins = compute_peaks_range(*s, 4000, 900000, 8, 0);
    REQUIRE(bins.size() == 8);
    REQUIRE(bins[7].max > 0.0f);
    REQUIRE(compute_peaks_range(*s, 5000, 6000, 8, 0).empty());
}

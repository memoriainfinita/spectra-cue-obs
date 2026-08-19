// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <ffmpeg_audio_source.h>
#include <wav_fixtures.h>

#include <filesystem>
#include <vector>

using namespace spectra::host;

TEST_CASE("opening a missing file returns null instead of throwing") {
    REQUIRE(FfmpegAudioSource::open("does-not-exist.wav", 48000, 2) == nullptr);
}

TEST_CASE("a 48 kHz file is delivered without resampling") {
    auto path = write_ramp_wav(48000, 2, 48000);   // 1 second
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->rate() == 48000);
    REQUIRE(s->channels() == 2);
    REQUIRE(s->length() == 48000);
    std::vector<float> l(4), r(4);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(4, out) == 4);
    REQUIRE(l[0] == Catch::Approx(0.0f).margin(1e-6));
    REQUIRE(l[3] == Catch::Approx(3.0f / 32768.0f).margin(1e-6));
}

TEST_CASE("a 44.1 kHz file is resampled to the mix rate") {
    auto path = write_ramp_wav(44100, 2, 44100);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->rate() == 48000);
    // One second in, one second out, within a resampler tail.
    REQUIRE(s->length() >= 47900);
    REQUIRE(s->length() <= 48100);
}

TEST_CASE("a mono file arrives on every channel of the mix") {
    auto path = write_ramp_wav(48000, 1, 4800);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->channels() == 2);
    std::vector<float> l(8), r(8);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(8, out) == 8);
    REQUIRE(l[5] == Catch::Approx(r[5]));
    // Measured, not chosen: the resampler spreads mono across the pair at -3 dB
    // (1/sqrt(2)), which is swresample's default. Written down here so that a
    // future change of gain shows up as a failing test rather than as a level
    // that quietly moved.
    REQUIRE(l[5] == Catch::Approx(5.0f / 32768.0f * 0.70710678f).margin(1e-6));
}

TEST_CASE("seeking lands on the exact sample even past a packet boundary") {
    // The reason positioning decodes forward from the previous packet: a
    // container seek is packet-granular, and 40001 is not a packet boundary.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->seek(40001));
    std::vector<float> l(2), r(2);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(2, out) == 2);
    // The ramp wraps every 32768 samples, so sample 40001 holds 7233/32768.
    REQUIRE(l[0] == Catch::Approx(7233.0f / 32768.0f).margin(1e-4));
    REQUIRE(l[1] == Catch::Approx(7234.0f / 32768.0f).margin(1e-4));
}

TEST_CASE("a source read to the end stops short instead of inventing samples") {
    auto path = write_ramp_wav(48000, 2, 1000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    std::vector<float> l(4096), r(4096);
    float* out[2] = {l.data(), r.data()};
    const std::size_t got = s->read(4096, out);
    REQUIRE(got == 1000);
    REQUIRE(s->read(4096, out) == 0);
}

TEST_CASE("seeking back to the start reads the head again") {
    // A loop that rewinds has to hand back the same material, not the tail of
    // whatever the resampler was still holding.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    std::vector<float> l(4), r(4);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(4, out) == 4);
    const float first = l[1];
    REQUIRE(s->seek(50000));
    REQUIRE(s->read(4, out) == 4);
    REQUIRE(s->seek(0));
    REQUIRE(s->read(4, out) == 4);
    REQUIRE(l[1] == Catch::Approx(first));
}

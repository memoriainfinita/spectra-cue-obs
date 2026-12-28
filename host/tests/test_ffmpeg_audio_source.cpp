// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <ffmpeg_audio_source.h>
#include <spectra_host/sample_index.h>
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
    // At unity, which is what an ffmpeg_source delivers: a mono file has the
    // same level in an audio cue as in a video cue.
    //
    // The resampler's own default is -3 dB (1/sqrt(2)), and this test asserted
    // it until a take measured what it costs: the derivation of a mono file
    // came out a constant 0.7071 of the file, which is every mono cue in a show
    // dropping 3 dB. Pinning a measured default is not the same as accepting
    // it, and the level is now set explicitly in build_resampler.
    REQUIRE(l[5] == Catch::Approx(5.0f / 32768.0f).margin(1e-6));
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

TEST_CASE("double speed consumes twice the file for the same block") {
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    s->set_rate(2.0);
    std::vector<float> l(1024), r(1024);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(1024, out) == 1024);          // the block size never changes
    // Output sample 1000 is file sample 2000, so its value is 2000/32768.
    REQUIRE(l[1000] == Catch::Approx(2000.0f / 32768.0f).margin(1e-3));
}

TEST_CASE("varispeed accepts a rate that is not a whole percent") {
    // 1.37 is not expressible as an integer speed_percent; this reader has no such clamp.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    s->set_rate(1.37);
    std::vector<float> l(1024), r(1024);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(1024, out) == 1024);
    REQUIRE(l[1000] == Catch::Approx(1370.0f / 32768.0f).margin(2e-3));
}

TEST_CASE("varispeed does not change the reported rate") {
    // The block clock is unaffected: what varies is how much file feeds a block.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    s->set_rate(0.5);
    REQUIRE(s->rate() == 48000);
}

TEST_CASE("varispeed shortens what is left to deliver") {
    // Two seconds of file at double speed is one second of delivery. The engine
    // counts what the reader hands out, so that is what length reports.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->length() == 96000);
    s->set_rate(2.0);
    REQUIRE(s->length() == 48000);
}

TEST_CASE("probed duration matches what the reader delivers") {
    auto path = write_ramp_wav(48000, 2, 72000);    // 1.5 s
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    std::int64_t delivered = 0;
    std::vector<float> l(1024), r(1024);
    float* out[2] = {l.data(), r.data()};
    for (;;) {
        std::size_t n = s->read(1024, out);
        delivered += static_cast<std::int64_t>(n);
        if (n < 1024) break;
    }
    REQUIRE(ms_from_samples(delivered, 48000) == spectra::Ms{1500});
    // And the length it declares is that same number, not a second derivation.
    REQUIRE(s->length() == delivered);
}

TEST_CASE("what a source declares is what it delivers, at any speed") {
    // The reader ends where length() says. A source that delivers less leaves it
    // waiting for samples that never come.
    for (std::uint32_t file_rate : {48000u, 44100u})
        for (double speed : {1.0, 0.5, 0.7, 1.3, 1.5, 2.0}) {
            auto path = write_ramp_wav(file_rate, 2, 100003);
            auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
            REQUIRE(s != nullptr);
            s->set_rate(speed);
            std::vector<float> l(4096), r(4096);
            float* out[2] = {l.data(), r.data()};
            std::int64_t total = 0;
            while (std::size_t got = s->read(4096, out)) total += static_cast<std::int64_t>(got);
            CAPTURE(file_rate, speed, total, s->length());
            CHECK(total >= s->length());
        }
}

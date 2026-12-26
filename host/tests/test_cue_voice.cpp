// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <spectra_host/cue_voice.h>

#include <atomic>
#include <memory>
#include <thread>
#include <vector>

using namespace spectra;
using namespace spectra::host;

namespace {
std::unique_ptr<CueVoice> voice(std::int64_t len = 100000) {
    ReaderRegion rg;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(len, 48000, 2), rg);
    rd->set_ring_capacity(4096);
    rd->prime();
    return std::make_unique<CueVoice>(std::move(rd), 48000);
}
struct Buf {
    std::vector<float> l, r;
    float* out[2];
    explicit Buf(std::size_t n) : l(n, -1.0f), r(n, -1.0f) { out[0] = l.data(); out[1] = r.data(); }
};
}   // namespace

TEST_CASE("master gain scales every sample") {
    auto v = voice();
    v->set_master(0.5f);
    Buf b(4);
    v->render(4, b.out);
    REQUIRE(b.l[0] == 0.0f);
    REQUIRE(b.l[2] == Catch::Approx(1.0f));   // sample index 2, halved
    REQUIRE(b.l[3] == Catch::Approx(1.5f));
}

TEST_CASE("a volume fade moves within one block instead of once per block") {
    // The point of C1: the ramp is applied per sample, so the first and last
    // sample of a block differ. The old path moved gain once every engine tick.
    auto v = voice();
    v->set_master(1.0f);
    v->arm_volume_fade(0.0f, 1.0f, Curve{}, Ms{1000});
    Buf b(480);   // 10 ms at 48 kHz
    v->render(480, b.out);
    // Source sample i has value i, so gain at i is b.l[i] / i.
    double g_early = b.l[48] / 48.0;
    double g_late = b.l[479] / 479.0;
    REQUIRE(g_late > g_early);
    REQUIRE(g_early == Catch::Approx(0.001).margin(0.002));
    REQUIRE(g_late == Catch::Approx(0.01).margin(0.002));
}

TEST_CASE("a fade in from a silent master is heard, and stays at its target") {
    // What an audio cue with a fade in does: silence first so nothing leaks
    // before the ramp, then the ramp. Its ends are levels, not a factor on top
    // of the master, which here would keep the cue silent to its end.
    auto v = voice();
    v->set_master(0.0f);
    v->arm_volume_fade(0.0f, 0.8f, Curve{}, Ms{10});
    Buf b(480);
    v->render(480, b.out);
    REQUIRE(b.l[240] / 240.0 == Catch::Approx(0.4).margin(0.01));
    Buf after(480);
    v->render(480, after.out);
    REQUIRE_FALSE(v->fading());
    REQUIRE(after.l[100] / 580.0 == Catch::Approx(0.8).margin(0.001));
}

TEST_CASE("a fade starts at the level it is given, not at that level squared") {
    auto v = voice();
    v->set_master(0.5f);
    v->arm_volume_fade(0.5f, 0.0f, Curve{}, Ms{1000});
    Buf b(480);
    v->render(480, b.out);
    REQUIRE(b.l[10] / 10.0 == Catch::Approx(0.5).margin(0.005));
}

TEST_CASE("a finished fade does not jump back to the level before it") {
    auto v = voice();
    v->set_master(1.0f);
    v->arm_volume_fade(1.0f, 0.25f, Curve{}, Ms{10});
    Buf b(480);
    v->render(480, b.out);
    Buf after(480);
    v->render(480, after.out);
    REQUIRE(after.l[0] / 480.0 == Catch::Approx(0.25).margin(0.001));
    REQUIRE(after.l[479] / 959.0 == Catch::Approx(0.25).margin(0.001));
}

TEST_CASE("a pan envelope attenuates the opposite channel per sample") {
    auto v = voice();
    v->set_master(1.0f);
    // Hard left for the whole file.
    v->set_pan_envelope({{Ms{0}, -1.0}, {Ms{10000}, -1.0}});
    Buf b(8);
    v->render(8, b.out);
    REQUIRE(b.l[4] == Catch::Approx(4.0f));
    REQUIRE(b.r[4] == Catch::Approx(0.0f).margin(0.0001));
}

TEST_CASE("the voice passes the reader state through") {
    ReaderRegion rg;
    rg.out = 4;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(1000, 48000, 2), rg);
    rd->set_ring_capacity(1024);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    Buf b(8);
    REQUIRE(v.render(8, b.out) == AudioReader::ReadState::exhausted);
}

TEST_CASE("the voice reads the envelope at the file position across a loop seam") {
    // A wrap inside the block means sample i is no longer at start + i. Without
    // undoing the wrap, the envelope is read past the loop end and every cue
    // with automation drifts a little further on every pass.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 480;      // 10 ms
    rg.play_count = 0;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    rd->set_ring_capacity(4096);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    v.set_master(1.0f);
    // Silent from 20 ms on. Nothing inside the loop may ever reach that.
    v.set_volume_envelope({{Ms{0}, 1.0}, {Ms{19}, 1.0}, {Ms{20}, 0.0}});
    Buf b(960);
    v.render(960, b.out);
    REQUIRE(b.l[479] == Catch::Approx(479.0f));   // last sample of the first pass
    REQUIRE(b.l[480] == Catch::Approx(0.0f));     // first of the second: index 0
    REQUIRE(b.l[959] == Catch::Approx(479.0f));   // and the pass repeats at full gain
}

TEST_CASE("an auto fade out reaches zero at its anchor") {
    auto v = voice();
    v->set_master(1.0f);
    // 10 ms of fade ending at sample 480.
    v->set_auto_fade_out(Ms{10}, Curve{}, 480);
    Buf b(480);
    v->render(480, b.out);
    // The whole block is inside the window: sample 10 is 9.79 ms from the anchor.
    REQUIRE(b.l[10] / 10.0 == Catch::Approx(0.9).margin(0.01));
    REQUIRE(b.l[240] / 240.0 == Catch::Approx(0.5).margin(0.01));
    REQUIRE(b.l[479] / 479.0 == Catch::Approx(0.0).margin(0.01));
}

TEST_CASE("a suspended voice does not move its reader") {
    // The engine repositions the reader as soon as suspend() returns. A block
    // that had looked at the flag just before it was raised and not yet said it
    // was rendering would go on to read the reader underneath the seek.
    ReaderRegion rg;
    rg.play_count = 0;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(4096, 48000, 2), rg);
    rd->set_ring_capacity(8192);
    rd->prime();
    CueVoice v(std::move(rd), 48000);

    std::atomic<bool> stop{false};
    std::thread clock([&] {
        std::vector<float> l(64), r(64);
        float* out[2] = {l.data(), r.data()};
        while (!stop) v.render(64, out);
    });
    int moved = 0;
    for (int i = 0; i < 200000; ++i) {
        v.suspend();
        const std::int64_t before = v.reader().position();
        for (volatile int spin = 0; spin < 200; ++spin) {}
        if (v.reader().position() != before) ++moved;
        v.unsuspend();
    }
    stop = true;
    clock.join();
    REQUIRE(moved == 0);
}

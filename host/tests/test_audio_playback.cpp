// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <fake_bus_sink.h>
#include <spectra_host/audio_playback.h>

#include <cstdlib>
#include <memory>
#include <vector>

using namespace spectra;
using namespace spectra::host;

namespace {
// Returned by pointer: an AudioPlayback registers itself with the clock and the
// pool, so it must not be copied or moved after construction.
std::unique_ptr<AudioPlayback> make(AudioClock& c, PrefetchPool& p) {
    return std::make_unique<AudioPlayback>(
        c, p, [](const std::string&) -> std::unique_ptr<AudioSource> {
            return std::make_unique<FakeAudioSource>(480000, 48000, 2);
        });
}
}   // namespace

TEST_CASE("a started cue reaches its bus") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    c.render_block();
    REQUIRE(bus.blocks.size() == 1);
    REQUIRE(bus.blocks[0].left[10] == Catch::Approx(10.0f));
}

TEST_CASE("the in point is where the first sample comes from") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    s.start_ms = Ms{1000};                  // 48000 samples in
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    pb->apply_in_point();
    c.render_block();
    REQUIRE(bus.blocks[0].left[0] == Catch::Approx(48000.0f));
}

TEST_CASE("a seek does not pause anything") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    // seek is relative to the in point, the same convention as today's
    // MediaPlayback::seek, which seeks to t + start_ms_. Here start_ms is 0.
    pb->seek(Ms{2000});
    pb->update(Ms{0});                      // parameter changes land at a block boundary
    c.render_block();
    REQUIRE(bus.blocks[0].left[0] == Catch::Approx(96000.0f));
}

TEST_CASE("stop takes the voice out of the clock") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    c.render_block();
    pb->stop();
    c.render_block();
    REQUIRE(bus.blocks[1].left[10] == Catch::Approx(0.0f));
}

TEST_CASE("a finished cue reports once through update") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    int finished = 0;
    auto pb = std::make_unique<AudioPlayback>(
        c, p, [](const std::string&) -> std::unique_ptr<AudioSource> {
            return std::make_unique<FakeAudioSource>(512, 48000, 2);
        });
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [&] { ++finished; }));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    c.render_block();
    REQUIRE(finished == 0);                 // the clock never calls up
    pb->update(Ms{0});
    REQUIRE(finished == 1);
    pb->update(Ms{5});
    REQUIRE(finished == 1);
}

TEST_CASE("the master posted before a block is the gain that block carries") {
    // The command lands at a block boundary, not halfway through one.
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(0.25f);
    c.render_block();
    REQUIRE(bus.blocks[0].left[100] == Catch::Approx(25.0f));
    REQUIRE(pb->volume() == Catch::Approx(0.25f));
}

TEST_CASE("a paused cue holds its position instead of advancing") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    c.render_block();
    pb->pause();
    c.render_block();
    REQUIRE(bus.blocks[1].left[10] == Catch::Approx(0.0f));
    REQUIRE(pb->media_time() == Ms{21});      // 1024 samples, not 2048
    pb->resume();
    c.render_block();
    REQUIRE(bus.blocks[2].left[0] == Catch::Approx(1024.0f));
}

TEST_CASE("the region of a looping cue comes from the settings in milliseconds") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    s.play_count = 0;
    s.loop_start_ms = Ms{10};      // 480
    s.loop_end_ms = Ms{20};        // 960
    s.start_ms = Ms{10};
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    REQUIRE(pb->vamping());
    c.render_block();
    // 1024 frames over a 480-frame region: 480..959, then twice round from 480.
    REQUIRE(bus.blocks[0].left[0] == Catch::Approx(480.0f));
    REQUIRE(bus.blocks[0].left[480] == Catch::Approx(480.0f));
    REQUIRE(pb->loops_done() == 2);
}

TEST_CASE("a cue that runs dry reports it through update") {
    // The clock notices and the engine thread announces: what the sink hears is
    // silence, and what the log gets is one entry, not one per block.
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    std::vector<UnderrunRun> seen;
    pb->set_fault_reporter([&](const UnderrunRun& r) { seen.push_back(r); });
    // Send the playhead somewhere the ring cannot serve, without re-priming it.
    pb->reader_for_test().set_position(400000);
    c.render_block();
    c.render_block();
    pb->update(Ms{0});
    REQUIRE(seen.size() == 1);
    REQUIRE(seen[0].blocks == 2);
}

TEST_CASE("a mix format change rebuilds the cue where it was") {
    // The sample index means nothing across a rate change; the file time does.
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    // The factory answers at whatever rate the clock now runs at.
    std::uint32_t open_rate = 48000;
    auto pb = std::make_unique<AudioPlayback>(
        c, p, [&open_rate](const std::string&) -> std::unique_ptr<AudioSource> {
            return std::make_unique<FakeAudioSource>(480000, open_rate, 2);
        });
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    c.render_block();                       // 1024 samples in: 21 ms
    REQUIRE(pb->media_time() == Ms{21});
    open_rate = 44100;
    c.reconfigure(44100, 2);
    // Within a millisecond, not to the sample: the position crosses the rate
    // change as milliseconds, and the conversion truncates at both ends, so
    // 21 ms of 48000ths comes back as sample 926 of 44100ths, which is 20 ms.
    const auto after = pb->media_time();
    REQUIRE(after.has_value());
    REQUIRE(std::abs(after->count() - 21) <= 1);
    c.set_anchor(0);
    c.render_block();
    REQUIRE(bus.blocks[1].left[0] == Catch::Approx(926.0f));
}

TEST_CASE("varispeed reaches the source that decodes") {
    // The old path applied it as an integer speed_percent. A cue at 2x that
    // played at 1x under C1 would be a regression nothing else would catch:
    // the block count is unchanged, so only the source can tell.
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    FakeAudioSource* raw = nullptr;
    auto pb = std::make_unique<AudioPlayback>(
        c, p, [&raw](const std::string&) -> std::unique_ptr<AudioSource> {
            auto s = std::make_unique<FakeAudioSource>(480000, 48000, 2);
            raw = s.get();
            return s;
        });
    MediaSettings s;
    s.file = "x.wav";
    s.rate = 2.0;
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    REQUIRE(raw != nullptr);
    REQUIRE(raw->asked_rate == Catch::Approx(2.0));
}

TEST_CASE("a cue at normal speed does not ask for varispeed") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeAudioSource* raw = nullptr;
    auto pb = std::make_unique<AudioPlayback>(
        c, p, [&raw](const std::string&) -> std::unique_ptr<AudioSource> {
            auto s = std::make_unique<FakeAudioSource>(480000, 48000, 2);
            raw = s.get();
            return s;
        });
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    c.release_pending();
    REQUIRE(raw->asked_rate == Catch::Approx(1.0));
}

TEST_CASE("a loop region decides how much RAM its reader gets") {
    // Measured before this rule existed: a 3 s region against the fixed 2 s ring
    // ran dry once per wrap, one block every 3,008 s, and the mix of two cues
    // diverged at the first seam of the member that did not fit.
    ReaderRegion fits;
    fits.play_count = 0;
    fits.loop_start = 0;
    fits.loop_end = 48000 * 3;      // 3 s
    REQUIRE(AudioPlayback::ring_capacity_for(fits, 48000) == 48000 * 3);

    // Below the default the ring does not shrink: a short region would leave a
    // reader with less than a block of slack for everything else it does.
    ReaderRegion tiny;
    tiny.play_count = 0;
    tiny.loop_start = 0;
    tiny.loop_end = 4800;           // 100 ms
    REQUIRE(AudioPlayback::ring_capacity_for(tiny, 48000) ==
            AudioPlayback::kDefaultRingSeconds * 48000);

    // And past the cap it streams, which is the declared limit rather than an
    // hour of audio held in RAM.
    ReaderRegion huge;
    huge.play_count = 0;
    huge.loop_start = 0;
    huge.loop_end = static_cast<std::int64_t>(48000) * 3600;
    REQUIRE(AudioPlayback::ring_capacity_for(huge, 48000) ==
            AudioPlayback::kDefaultRingSeconds * 48000);

    // A cue that is not looping streams whatever its length: there is no seam
    // to protect.
    ReaderRegion once;
    once.play_count = 1;
    once.loop_start = 0;
    once.loop_end = 48000 * 3;
    REQUIRE(AudioPlayback::ring_capacity_for(once, 48000) ==
            AudioPlayback::kDefaultRingSeconds * 48000);
}

// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/media_playback.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;
using namespace std::chrono_literals;

TEST_CASE("effective media duration: infinite for loop, scaled by rate otherwise") {
    using ms = std::chrono::milliseconds;
    REQUIRE(effective_media_duration(ms{1000}, 1.0, 1, ms{0}) == ms{1000});
    REQUIRE(effective_media_duration(ms{1000}, 2.0, 1, ms{0}) == ms{500});
    REQUIRE_FALSE(effective_media_duration(ms{1000}, 1.0, 0, ms{0}).has_value());   // loop
    REQUIRE_FALSE(effective_media_duration(std::nullopt, 1.0, 1, ms{0}).has_value());
}

TEST_CASE("effective_media_duration subtracts the in-point") {
    using ms = std::chrono::milliseconds;
    // 10s file, in-point 4s, rate 1 -> 6s usable
    REQUIRE(effective_media_duration(ms{10000}, 1.0, 1, ms{4000}) == ms{6000});
    // rate 2 halves the timeline length: (10000-4000)/2 = 3000
    REQUIRE(effective_media_duration(ms{10000}, 2.0, 1, ms{4000}) == ms{3000});
    // in-point at/after the end -> unknown (no negative window)
    REQUIRE_FALSE(effective_media_duration(ms{4000}, 1.0, 1, ms{4000}).has_value());
    // loop stays infinite regardless of in-point
    REQUIRE_FALSE(effective_media_duration(ms{10000}, 1.0, 0, ms{4000}).has_value());
}

TEST_CASE("effective_media_duration multiplies the usable window by finite play_count") {
    using ms = std::chrono::milliseconds;
    // 10s file, in-point 4s, rate 1, 3 plays -> 3 * 6000 = 18000
    REQUIRE(effective_media_duration(ms{10000}, 1.0, 3, ms{4000}) == ms{18000});
    // rate 2 halves each pass: 3 * (6000/2) = 9000
    REQUIRE(effective_media_duration(ms{10000}, 2.0, 3, ms{4000}) == ms{9000});
    // single play unchanged
    REQUIRE(effective_media_duration(ms{1000}, 1.0, 1, ms{0}) == ms{1000});
    // infinite stays unknown
    REQUIRE_FALSE(effective_media_duration(ms{1000}, 1.0, 0, ms{0}).has_value());
}

TEST_CASE("effective_media_duration is trimmed by the out-point") {
    using ms = std::chrono::milliseconds;
    // base 10s, in 1s, out 6s -> window 5s
    REQUIRE(effective_media_duration(ms{10000}, 1.0, 1, ms{1000}, ms{6000}) == ms{5000});
    // out beyond the file is clamped to the file (no extension)
    REQUIRE(effective_media_duration(ms{10000}, 1.0, 1, ms{0}, ms{99000}) == ms{10000});
    // out at or before the in-point yields no usable window
    REQUIRE_FALSE(effective_media_duration(ms{10000}, 1.0, 1, ms{5000}, ms{5000}).has_value());
    // infinite play count stays indefinite regardless of the out
    REQUIRE_FALSE(effective_media_duration(ms{10000}, 1.0, 0, ms{0}, ms{6000}).has_value());
    // absent out (default) leaves the duration unchanged
    REQUIRE(effective_media_duration(ms{10000}, 1.0, 1, ms{1000}) == ms{9000});
}

TEST_CASE("finite_loop_duration adds (N-1) region passes to the window") {
    using ms = std::chrono::milliseconds;
    // base 10s, in 0, out none(->10s), region [2s,6s], loop_count 3 -> 10000 + 2*4000 = 18000
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 0, 3, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{18000});
    // loop_count 1 -> just the window
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 0, 1, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{10000});
    // out at 8s: window 8000 + 2*4000 = 16000
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 0, 3, ms{0}, ms{8000}, ms{2000}, ms{6000}) == ms{16000});
    // rate 2 halves it
    REQUIRE(finite_loop_duration(ms{10000}, 2.0, 0, 3, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{9000});
    // loop_count 0 -> infinite
    REQUIRE_FALSE(finite_loop_duration(ms{10000}, 1.0, 0, 0, ms{0}, std::nullopt, ms{2000}, ms{6000}).has_value());
    // no explicit region -> infinite for play_count 0
    REQUIRE_FALSE(finite_loop_duration(ms{10000}, 1.0, 0, 3, ms{0}, std::nullopt, std::nullopt, std::nullopt).has_value());
    // finite play_count -> falls back to the plain window
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 1, 3, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{10000});
    // out-derived region (no explicit handles), loop_count 2 -> 2 * (6000-0) = 12000
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 0, 2, ms{0}, ms{6000}, std::nullopt, std::nullopt) == ms{12000});
}

TEST_CASE("media playback: create acquires a channel and configures, attach assigns it") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create("spectra_audio", s, {}));
    REQUIRE(pool.in_use(50));
    REQUIRE_FALSE(obs.channels[50]);            // not attached yet
    mp.attach_to_channel();
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->settings.file == "a.wav");
    mp.stop();
    REQUIRE_FALSE(pool.in_use(50));
    REQUIRE(obs.rec(h)->released);
}

TEST_CASE("media playback: create fails cleanly when the pool is exhausted") {
    FakeObsBackend obs; ChannelPool pool(50, 50);
    (void)pool.acquire();
    MediaPlayback mp(obs, pool);
    REQUIRE_FALSE(mp.create("spectra_audio", MediaSettings{}, {}));
}

TEST_CASE("media playback: volume fade advances and freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    MediaPlayback mp(obs, pool);
    REQUIRE(mp.create("spectra_audio", MediaSettings{}, {}));
    mp.attach_to_channel();
    auto h = obs.channels[50];
    mp.arm_volume_fade(1.0f, 0.0f, Curve{}, std::chrono::milliseconds{100});
    mp.update(std::chrono::milliseconds{0});
    mp.update(std::chrono::milliseconds{50});
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    mp.pause();
    mp.update(std::chrono::milliseconds{90});          // ignored while paused
    mp.resume();
    mp.update(std::chrono::milliseconds{140});          // reseat: no gap, still 0.5
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    mp.update(std::chrono::milliseconds{190});          // +50 -> done
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("create_for_bus acquires no channel") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    REQUIRE(pool.acquire().has_value());   // both channels still free
    REQUIRE(pool.acquire().has_value());
}

TEST_CASE("MediaPlayback attaches to multiple send buses and detaches all on stop") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);                 // bus mode (no channel)
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("spectra_audio", s, {}));
    SourceHandle busA{reinterpret_cast<void*>(0x100)};
    SourceHandle busB{reinterpret_cast<void*>(0x200)};
    // NOTE: use real bus handles from a BusManager in integration; here we only
    // check attach/detach bookkeeping on the created member.
    mp.attach_send(busA, 1.0f);
    mp.attach_send(busB, 0.25f);
    mp.set_master(0.5f);
    auto* rec = obs.sources.back().get();
    REQUIRE(rec->sends.at(busA.ptr) == Catch::Approx(1.0f));
    REQUIRE(rec->sends.at(busB.ptr) == Catch::Approx(0.25f));
    REQUIRE(rec->master == Catch::Approx(0.5f));
    mp.stop();
    REQUIRE(rec->sends.empty());
}

TEST_CASE("attach_send records membership, silences the direct path and sets trim") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    mp.attach_send(bus, 0.5f);
    auto* rec = obs.rec(mp.handle());
    REQUIRE(rec->sends.count(bus.ptr) == 1);
    REQUIRE(rec->track_mask == 0);
    REQUIRE(rec->monitoring == MonitoringType::none);
    REQUIRE(rec->sends.at(bus.ptr) == Catch::Approx(0.5f));
}

TEST_CASE("volume fade after attach ramps the master, not the source volume") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    mp.attach_send(bus, 1.0f);
    auto* rec = obs.rec(mp.handle());
    float before = rec->volume;
    mp.arm_volume_fade(1.0f, 0.0f, spectra::Curve{}, spectra::Ms{100});
    mp.update(spectra::Ms{0});
    mp.update(spectra::Ms{100});
    REQUIRE(rec->master == Catch::Approx(0.0f));
    REQUIRE(rec->volume == before);   // untouched: the mix owns the cue volume
}

TEST_CASE("stop detaches the member and releases the source") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    {
        MediaPlayback mp(obs, pool);
        MediaSettings s; s.file = "a.wav";
        REQUIRE(mp.create_for_bus("m", s, {}));
        mp.attach_send(bus, 1.0f);
    }   // destructor stops
    REQUIRE(obs.sources.back()->released);
    REQUIRE(obs.sources.back()->sends.empty());   // detached before release
}

TEST_CASE("channel mode and bus attach coexist (video pattern)") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "v.mp4";
    REQUIRE(mp.create("v", s, {}));
    mp.attach_to_channel();
    mp.attach_send(bus, 1.0f);
    auto* rec = obs.rec(mp.handle());
    REQUIRE(rec->channel_assigned);
    REQUIRE(rec->sends.count(bus.ptr) == 1);
}

TEST_CASE("MediaPlayback::seek gates the source and offsets by the in-point", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);                    // bus-mode ctor (no channel)
    MediaSettings s;
    s.file = "a.wav";
    s.start_ms = 200ms;                       // in-point
    REQUIRE(mp.create_for_bus("m", s, {}));
    obs.sources.back()->media_ops.clear();    // ignore create ops

    mp.seek(500ms);

    auto& ops = obs.sources.back()->media_ops;
    REQUIRE(ops == std::vector<std::string>{"pause", "seek", "resume"});
    REQUIRE(obs.sources.back()->time == 700ms);   // 500 playback + 200 in-point
}

TEST_CASE("MediaPlayback::seek leaves a paused source paused", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    mp.pause();
    obs.sources.back()->media_ops.clear();

    mp.seek(300ms);

    auto& ops = obs.sources.back()->media_ops;
    REQUIRE(ops == std::vector<std::string>{"pause", "seek"});   // no resume
    REQUIRE(obs.sources.back()->paused == true);
}

TEST_CASE("MediaPlayback finite play_count loops then fires on_finished once", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 3; s.start_ms = 200ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    obs.rec(h)->media_ops.clear();
    obs.end_media(h); mp.update(0ms);       // pass 1 ends -> restart+seek
    REQUIRE(finished == 0);
    REQUIRE(obs.rec(h)->time == 200ms);     // reseated to in-point
    REQUIRE(mp.plays_done() == 1);
    obs.end_media(h); mp.update(0ms);       // pass 2
    REQUIRE(finished == 0);
    obs.end_media(h); mp.update(0ms);       // pass 3 -> true end
    REQUIRE(finished == 1);
    obs.end_media(h); mp.update(0ms);       // extra -> no re-fire
    REQUIRE(finished == 1);
}

TEST_CASE("MediaPlayback infinite loop with in-point never finishes", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 0; s.looping = false; s.start_ms = 500ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    for (int i = 0; i < 5; ++i) { obs.end_media(h); mp.update(0ms); }
    REQUIRE(finished == 0);
    REQUIRE(obs.rec(h)->time == 500ms);
}

TEST_CASE("MediaPlayback native infinite loop wires no ended signal", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 0; s.looping = true; s.start_ms = 0ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    obs.end_media(mp.handle()); mp.update(0ms);   // empty on_ended -> nothing bumped
    REQUIRE(finished == 0);
}

TEST_CASE("MediaPlayback single play fires on_finished at first end", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 1;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    obs.end_media(mp.handle()); mp.update(0ms);
    REQUIRE(finished == 1);
}

TEST_CASE("MediaPlayback pass end is a no-op after stop", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 3;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto* rec = obs.sources.back().get();
    mp.stop();                              // releases the handle (handle_ = null)
    if (rec->on_ended) rec->on_ended();     // media_ended racing after stop: bumps atomic
    mp.update(0ms);                         // processed on engine thread: handle_ null -> guarded
    REQUIRE(finished == 0);                 // no crash, no fire
}

TEST_CASE("loop region returns to loop start by position", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    REQUIRE(mp.vamping());

    obs.rec(h)->time = 5000ms;
    mp.update(0ms);
    REQUIRE(obs.rec(h)->time == 5000ms);          // inside the region: no jump

    obs.rec(h)->media_ops.clear();
    obs.rec(h)->time = 6100ms;
    mp.update(10ms);
    REQUIRE(obs.rec(h)->time == 2000ms);          // jumped back to loop start
    REQUIRE(obs.rec(h)->media_ops == std::vector<std::string>{"pause", "seek", "resume"});
    REQUIRE(finished == 0);
}

TEST_CASE("a paused instance does not vamp", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    auto h = mp.handle();
    mp.pause();
    obs.rec(h)->time = 6100ms;
    mp.update(10ms);
    REQUIRE(obs.rec(h)->time == 6100ms);          // frozen
}

TEST_CASE("an inverted loop region is ignored", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 6000ms; s.loop_end_ms = 2000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    REQUIRE_FALSE(mp.vamping());
}

TEST_CASE("a single-play cue ends at its out-point by position", "[media_playback]") {
    // The engine schedules no stop at the out: it is enforced here.
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 1; s.out_ms = 4000ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    obs.rec(mp.handle())->time = 4000ms;
    mp.update(10ms);
    REQUIRE(finished == 1);
}

TEST_CASE("devamp leaves the loop and the tail ends at the out-point", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();

    mp.devamp();
    REQUIRE_FALSE(mp.vamping());

    obs.rec(h)->time = 6100ms;
    mp.update(10ms);
    REQUIRE(obs.rec(h)->time == 6100ms);     // no jump back: playing the tail
    REQUIRE(finished == 0);

    obs.rec(h)->time = 9000ms;
    mp.update(20ms);
    REQUIRE(finished == 1);                   // out-point ends the cue

    obs.rec(h)->time = 9500ms;
    mp.update(30ms);
    REQUIRE(finished == 1);                   // guarded by done_
}

TEST_CASE("devamp on a non-vamping instance is a no-op", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    mp.devamp();
    REQUIRE_FALSE(mp.vamping());
}

TEST_CASE("devamped region cue with no explicit out ends at the file end", "[media_playback]") {
    // Region, infinite, out empty -> tail plays to file end; media_ended must
    // end the cue, not restart it.
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms;   // out empty
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    mp.devamp();
    obs.end_media(mp.handle());   // file reached its end
    mp.update(10ms);
    REQUIRE(finished == 1);       // ended, not restarted
}

TEST_CASE("seeking past the loop end implicitly devamps", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    REQUIRE(mp.vamping());
    mp.seek(7000ms);              // playback time; start_ms_ is 0 here
    REQUIRE_FALSE(mp.vamping());  // dragged into the tail: do not yank back
}

TEST_CASE("seeking inside the loop keeps vamping", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    mp.seek(3000ms);
    REQUIRE(mp.vamping());
}

TEST_CASE("finite loop_count repeats the region then auto-devamps into the tail", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms; s.loop_count = 3;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    REQUIRE(mp.vamping());

    obs.rec(h)->time = 6100ms; mp.update(0ms);              // pass 1 -> jump back
    REQUIRE(obs.rec(h)->time == 2000ms);
    REQUIRE(mp.vamping());
    REQUIRE(mp.region_consumed() == 4000ms);

    obs.rec(h)->time = 6100ms; mp.update(0ms);              // pass 2 -> jump back
    REQUIRE(obs.rec(h)->time == 2000ms);
    REQUIRE(mp.region_consumed() == 8000ms);

    obs.rec(h)->time = 6100ms; mp.update(0ms);              // pass 3 -> auto-devamp, no jump
    REQUIRE(obs.rec(h)->time == 6100ms);
    REQUIRE_FALSE(mp.vamping());
    REQUIRE(mp.region_consumed() == 8000ms);                // last pass not accumulated
    REQUIRE(finished == 0);

    obs.rec(h)->time = 9000ms; mp.update(10ms);             // tail ends at the out-point
    REQUIRE(finished == 1);
}

TEST_CASE("the position published during a loop jump does not double-count the pass",
          "[media_playback]") {
    // s105, measured on the real bar: a spike of ~20 points at every loop
    // point, lasting the ~100 ms the seek takes to land. The crossing adds the
    // closed pass to region_consumed_ at once, while the backend keeps
    // reporting the pre-jump position, so whoever adds the two (audio_cue.cpp,
    // for the progress bar) counts the region twice for that window.
    FakeObsBackend obs;
    obs.seek_latency = 3;        // media_time keeps the old position for 3 polls
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms; s.loop_count = 3;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    auto h = mp.handle();

    obs.rec(h)->time = 6100ms;
    mp.update(0ms);                              // crossing: the pass is counted
    REQUIRE(mp.region_consumed() == 4000ms);
    REQUIRE(mp.media_time() == 2000ms);          // where the jump is headed, not 6100
}

TEST_CASE("loop_count of 1 plays the region once then into the tail", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms; s.loop_count = 1;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    auto h = mp.handle();
    obs.rec(h)->time = 6100ms; mp.update(0ms);
    REQUIRE(obs.rec(h)->time == 6100ms);                    // no jump back
    REQUIRE_FALSE(mp.vamping());
    REQUIRE(mp.region_consumed() == 0ms);
}

TEST_CASE("finite loop_count counts region passes at the file end (no tail)", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.loop_count = 2;   // no out: ends at file end
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    obs.end_media(h); mp.update(0ms);     // pass 1 via EOF -> restart
    REQUIRE(finished == 0);
    obs.end_media(h); mp.update(0ms);     // pass 2 via EOF -> finish (no tail)
    REQUIRE(finished == 1);
}

TEST_CASE("finite loop_count without explicit handles loops the in..out region", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0; s.out_ms = 6000ms; s.loop_count = 2;   // region [0, 6000]
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    auto h = mp.handle();
    REQUIRE(mp.vamping());
    obs.rec(h)->time = 6100ms; mp.update(0ms);   // pass 1 -> jump to loop start (0)
    REQUIRE(obs.rec(h)->time == 0ms);
    REQUIRE(mp.vamping());
    obs.rec(h)->time = 6100ms; mp.update(0ms);   // pass 2 -> auto-devamp
    REQUIRE_FALSE(mp.vamping());
}

TEST_CASE("stale media_time after the loop jump does not double-count passes", "[media_playback]") {
    // Real OBS applies seeks on the media thread: for a few ticks after the
    // jump back, media_time still reports a position past loop_end. Those
    // stale polls must not count extra region passes.
    FakeObsBackend obs;
    obs.seek_latency = 3;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms; s.loop_count = 3;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();

    obs.rec(h)->time = 6100ms; mp.update(0ms);   // pass 1 -> jump back (in flight)
    REQUIRE(mp.loops_done() == 1);
    mp.update(0ms);                              // stale poll: still past loop_end
    REQUIRE(mp.loops_done() == 1);               // not double-counted
    REQUIRE(mp.vamping());
    mp.update(0ms);                              // seek lands at loop start
    REQUIRE(obs.rec(h)->time == 2000ms);

    obs.rec(h)->time = 6100ms; mp.update(0ms);   // pass 2 -> jump back
    REQUIRE(mp.loops_done() == 2);
    mp.update(0ms); mp.update(0ms);              // stale + landing
    REQUIRE(mp.loops_done() == 2);

    obs.rec(h)->time = 6100ms; mp.update(0ms);   // pass 3 -> auto-devamp, no jump
    REQUIRE(mp.loops_done() == 3);
    REQUIRE_FALSE(mp.vamping());
    REQUIRE(finished == 0);
    obs.rec(h)->time = 9000ms; mp.update(0ms);   // tail ends at the out-point
    REQUIRE(finished == 1);
}

TEST_CASE("region ending at the out-point repeats fully despite stale polls", "[media_playback]") {
    // loop_end == out: a stale poll after the jump back must neither count a
    // pass nor trip the out-point end (the cue would die after one pass).
    FakeObsBackend obs;
    obs.seek_latency = 3;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 6000ms; s.loop_count = 3;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();

    obs.rec(h)->time = 6000ms; mp.update(0ms);   // pass 1 -> jump back (in flight)
    mp.update(0ms);                              // stale poll
    REQUIRE(mp.loops_done() == 1);
    REQUIRE(mp.vamping());
    REQUIRE(finished == 0);                      // out-point must not fire while stale
    mp.update(0ms);                              // seek lands

    obs.rec(h)->time = 6000ms; mp.update(0ms);   // pass 2
    mp.update(0ms); mp.update(0ms);
    REQUIRE(mp.loops_done() == 2);
    REQUIRE(finished == 0);

    obs.rec(h)->time = 6000ms; mp.update(0ms);   // pass 3 -> auto-devamp, empty tail
    REQUIRE(mp.loops_done() == 3);
    mp.update(0ms);                              // out-point ends the cue
    REQUIRE(finished == 1);
}

TEST_CASE("loops_total and loops_done report region and whole-clip passes", "[media_playback]") {
    FakeObsBackend obs;
    {   // region finite loop
        MediaPlayback mp(obs);
        MediaSettings s; s.file = "a.wav"; s.play_count = 0;
        s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.loop_count = 3;
        REQUIRE(mp.create_for_bus("m", s, [] {}));
        auto h = mp.handle();
        REQUIRE(mp.loops_total() == 3);
        REQUIRE(mp.loops_done() == 0);
        obs.rec(h)->time = 6100ms; mp.update(0ms);
        REQUIRE(mp.loops_done() == 1);
    }
    {   // whole-clip finite play (the remapped case)
        MediaPlayback mp(obs);
        MediaSettings s; s.file = "a.wav"; s.play_count = 2;
        REQUIRE(mp.create_for_bus("m", s, [] {}));
        REQUIRE(mp.loops_total() == 2);
        REQUIRE(mp.loops_done() == 0);
    }
    {   // infinite region -> total 0
        MediaPlayback mp(obs);
        MediaSettings s; s.file = "a.wav"; s.play_count = 0;
        s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms;   // no loop_count
        REQUIRE(mp.create_for_bus("m", s, [] {}));
        REQUIRE(mp.loops_total() == 0);
    }
}

TEST_CASE("loop_count 0 keeps the region infinite (regression)", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms;       // loop_count defaults to 0
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    auto h = mp.handle();
    for (int i = 0; i < 5; ++i) {
        obs.rec(h)->time = 6100ms; mp.update(0ms);
        REQUIRE(obs.rec(h)->time == 2000ms);
    }
    REQUIRE(mp.vamping());
}

TEST_CASE("envelope multiplies the master gain at the media position", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;
    s.volume_envelope = {{Ms{0}, 1.0}, {Ms{1000}, 0.0}};   // ramp 1 -> 0 over 1s
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(0.8f);
    obs.rec(mp.handle())->time = Ms{500};                  // mid ramp -> env 0.5
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.4f).margin(0.001));  // 0.8 * 0.5
}

TEST_CASE("fake set_source_balance records per-source balance", "[media_playback]") {
    FakeObsBackend obs;
    auto h = obs.create_media_source("m", {}, [] {});
    obs.set_source_balance(h, -0.5f);
    REQUIRE(obs.rec(h)->source_balance == Catch::Approx(-0.5f));
}

TEST_CASE("pan envelope writes source balance at the media position", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;
    s.pan_envelope = {{Ms{0}, -1.0}, {Ms{1000}, 1.0}};   // L -> R over 1s
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    obs.rec(mp.handle())->time = Ms{500};                // midpoint -> 0.0 center
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->source_balance == Catch::Approx(0.0f).margin(0.001));
}

TEST_CASE("no pan lane: source balance is left untouched", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "x"; s.play_count = 1;     // no pan_envelope
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    obs.rec(mp.handle())->source_balance = 0.7f;         // sentinel
    obs.rec(mp.handle())->time = Ms{500};
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->source_balance == Catch::Approx(0.7f).margin(0.001));  // untouched
}

TEST_CASE("no envelope: update does not rewrite gain without a fade", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;                        // no volume_envelope
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(0.7f);
    obs.rec(mp.handle())->master = 0.9f;                   // sentinel
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.9f).margin(0.001));  // untouched
}

TEST_CASE("auto fade-out decays the gain approaching the natural end", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 1; s.out_ms = 4000ms;
    s.fade_out_ms = 1000ms;                                   // last second fades
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    obs.rec(mp.handle())->master = 0.9f;                      // sentinel: prove a write
    obs.rec(mp.handle())->time = 3500ms;                      // 500 before out, half the window
    mp.update(0ms);
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.5f).margin(0.01));  // even with no envelope
    REQUIRE(mp.fadeout_factor() == Catch::Approx(0.5).margin(0.01));
}

TEST_CASE("auto fade-out multiplies with the envelope", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 1; s.out_ms = 4000ms; s.fade_out_ms = 1000ms;
    s.volume_envelope = {{0ms, 0.8}, {10000ms, 0.8}};         // flat 0.8
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    obs.rec(mp.handle())->time = 3500ms;                      // factor 0.5
    mp.update(0ms);
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.4f).margin(0.01));  // 0.8 * 0.5
}

TEST_CASE("auto fade-out does not fire on an infinite loop", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;                       // infinite, no region
    s.natural_end_ms = 4000ms; s.fade_out_ms = 1000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    obs.rec(mp.handle())->master = 0.9f;                      // sentinel
    obs.rec(mp.handle())->time = 3500ms;
    mp.update(0ms);
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.9f).margin(0.01));  // untouched
    REQUIRE(mp.fadeout_factor() == Catch::Approx(1.0));
}

TEST_CASE("auto fade-out fires only on the last pass of a finite count", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 2; s.natural_end_ms = 1000ms; s.fade_out_ms = 200ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    auto h = mp.handle();
    obs.rec(h)->time = 900ms;                                 // inside the last-100ms window
    mp.update(0ms);
    REQUIRE(mp.fadeout_factor() == Catch::Approx(1.0));       // pass 1: not the last pass
    obs.end_media(h); mp.update(0ms);                         // pass 1 ends -> restart, plays_done 1
    obs.rec(h)->time = 900ms;
    mp.update(0ms);
    REQUIRE(mp.fadeout_factor() == Catch::Approx(0.5).margin(0.01));  // last pass: fading
}

TEST_CASE("auto fade-out fires on the devamped tail", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms;
    s.fade_out_ms = 1000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    auto h = mp.handle();
    REQUIRE(mp.fadeout_factor() == Catch::Approx(1.0));       // vamping: no fade yet (factor stale=1)
    mp.devamp();
    obs.rec(h)->time = 8500ms;                                // 500 before out, half the window
    mp.update(0ms);
    REQUIRE(mp.fadeout_factor() == Catch::Approx(0.5).margin(0.01));
}

TEST_CASE("auto fade-out restores full gain after seeking back out of the window", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 1; s.out_ms = 4000ms; s.fade_out_ms = 1000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    auto h = mp.handle();
    obs.rec(h)->time = 3500ms; mp.update(0ms);                // in window -> 0.5
    REQUIRE(obs.rec(h)->master == Catch::Approx(0.5f).margin(0.01));
    obs.rec(h)->time = 1000ms; mp.update(0ms);                // back out of window
    REQUIRE(obs.rec(h)->master == Catch::Approx(1.0f).margin(0.01));  // restored
}

TEST_CASE("no envelope: a completing fade still writes its final value", "[media_playback]") {
    // Regression guard: the finishing tick clears vol_.active() inside advance(),
    // but the fade's endpoint must still be written (fade-out must reach 0).
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;                        // no volume_envelope
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    mp.arm_volume_fade(1.0f, 0.0f, spectra::Curve{}, Ms{100});   // fade to silence
    mp.update(Ms{0});
    mp.update(Ms{100});                                    // completes exactly at the end
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.0f).margin(0.001));
}

TEST_CASE("media playback satisfies the playback contract") {
    // The point of the contract: audio_cue can hold whatever implements it.
    FakeObsBackend obs;
    std::unique_ptr<Playback> p = std::make_unique<MediaPlayback>(obs);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(p->create_for_bus("spectra_audio", s, [] {}));
    REQUIRE(p->media_time().has_value());
    p->stop();
}

TEST_CASE("auto fade-out ends with the file when the out-point is past it", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 1; s.out_ms = 9000ms; s.natural_end_ms = 4000ms;
    s.fade_out_ms = 1000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    obs.rec(mp.handle())->time = 3500ms;
    mp.update(0ms);
    REQUIRE(mp.fadeout_factor() == Catch::Approx(0.5).margin(0.01));
}

TEST_CASE("a play count with an out-point plays every pass", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 2; s.start_ms = 500ms; s.out_ms = 2000ms;
    s.natural_end_ms = 4000ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    obs.rec(h)->time = 2010ms;
    mp.update(0ms);
    REQUIRE(finished == 0);
    REQUIRE(mp.plays_done() == 1);
    obs.rec(h)->time = 2030ms;              // the seek has not landed yet
    mp.update(20ms);
    REQUIRE(finished == 0);
    REQUIRE(mp.plays_done() == 1);
    obs.rec(h)->time = 600ms;
    mp.update(40ms);
    obs.rec(h)->time = 2010ms;
    mp.update(60ms);
    REQUIRE(finished == 1);
}

// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <fake_bus_sink.h>
#include <spectra_host/audio_cue.h>
#include <spectra_host/audio_playback.h>
#include <spectra_host/bus_manager.h>
#include "fake_obs_backend.h"

#include <filesystem>
#include <fstream>

using namespace spectra;
using namespace spectra::host;

namespace {
struct BusFixture {
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    spectra::EventBus events;
    BusManager buses{obs, pool, events, MonitoringType::none};
    BusFixture() {
        spectra::Show s;
        s.buses.push_back(spectra::Bus::main());
        spectra::Bus fx; fx.id = "bus-fx"; fx.name = "FX";
        s.buses.push_back(fx);
        buses.reconcile(s);
    }
    // The cue's member source is the last one created after the two bus sources.
    FakeObsBackend::SourceRec* member() { return obs.sources.back().get(); }
    SourceHandle member_handle() { return SourceHandle{obs.sources.back().get()}; }
};

Cue make_audio(const std::string& file) {
    Cue c = Cue::make("1", "audio");
    c.target = file;
    return c;
}

// An audio cue over the chain the product plays it with, on a clock the test
// turns by hand. Sample i of the fake source has value i, so a sample over its
// index is the gain it left with.
struct ClockedCue {
    BusFixture f;
    AudioClock clock{48000, 2};
    PrefetchPool pool;
    FakeBusSink sink;
    AudioCueType type{f.obs, f.buses, [this] {
        return std::make_unique<AudioPlayback>(
            clock, pool, [](const std::string&) -> std::unique_ptr<AudioSource> {
                return std::make_unique<FakeAudioSource>(480000, 48000, 2);
            });
    }};
    std::unique_ptr<CueInstance> inst;

    explicit ClockedCue(const Cue& c) {
        void* bus = f.buses.resolve("main").ptr;
        clock.add_bus(bus, &sink);
        inst = type.create_instance(c, {});
        REQUIRE(inst->start());
        clock.release_pending();
    }
    void run(int blocks) {
        for (int i = 0; i < blocks; ++i) clock.render_block();
    }
    double gain_at(std::size_t sample) const {
        const std::size_t n = sink.blocks.front().left.size();
        return sink.blocks.at(sample / n).left[sample % n] / static_cast<double>(sample);
    }
    std::size_t played() const {
        return sink.blocks.size() * sink.blocks.front().left.size();
    }
};
}  // namespace

TEST_CASE("fake backend records per-bus send gains and master") {
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    spectra::EventBus events;
    BusManager buses{obs, pool, events, MonitoringType::none};
    spectra::Show s;
    s.buses.push_back(spectra::Bus::main());
    spectra::Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    buses.reconcile(s);
    SourceHandle main_h = buses.resolve("main");
    SourceHandle fx_h = buses.resolve("bus-fx");
    SourceHandle m = obs.create_media_source("m", {}, {});
    obs.attach_to_bus(main_h, m);
    obs.attach_to_bus(fx_h, m);
    obs.set_send_gain(main_h, m, 1.0f);
    obs.set_send_gain(fx_h, m, 0.25f);
    obs.set_source_master(m, 0.5f);
    auto* rec = obs.rec(m);
    REQUIRE(rec->sends.at(main_h.ptr) == Catch::Approx(1.0f));
    REQUIRE(rec->sends.at(fx_h.ptr) == Catch::Approx(0.25f));
    REQUIRE(rec->master == Catch::Approx(0.5f));
    obs.detach_from_bus(fx_h, m);
    REQUIRE(rec->sends.count(fx_h.ptr) == 0);
    REQUIRE(rec->sends.count(main_h.ptr) == 1);
}

TEST_CASE("audio cue validates file existence and reports descriptor") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    REQUIRE(type.id() == "audio");
    REQUIRE(type.descriptor().default_fade_param == std::string("volume"));

    auto tmp = std::filesystem::temp_directory_path() / "spectra_test_audio.wav";
    { std::ofstream out(tmp); out << "x"; }
    REQUIRE(type.validate(make_audio(tmp.string())));       // exists
    REQUIRE_FALSE(type.validate(make_audio("")));           // empty target
    REQUIRE_FALSE(type.validate(make_audio("no_such_file_98765.wav")));  // missing
    std::filesystem::remove(tmp);
}

TEST_CASE("an audio cue sends to its bus with the master applied") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 0.4},
                {"sends", {{{"bus", "bus-fx"}, {"level", 1.0}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    SourceHandle fx = f.buses.resolve("bus-fx");
    REQUIRE(member->sends.at(fx.ptr) == Catch::Approx(1.0f));   // send trim
    REQUIRE(member->master == Catch::Approx(0.4f));             // master = volume
    REQUIRE_FALSE(member->channel_assigned);
    REQUIRE(f.pool.acquire().has_value());   // pool untouched by audio cues
}

TEST_CASE("an audio cue sends to two buses at their own levels") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 1.0},
                {"sends", {{{"bus", "main"}, {"level", 1.0}},
                           {{"bus", "bus-fx"}, {"level", 0.25}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    REQUIRE(member->sends.at(f.buses.resolve("main").ptr) == Catch::Approx(1.0f));
    REQUIRE(member->sends.at(f.buses.resolve("bus-fx").ptr) == Catch::Approx(0.25f));
}

TEST_CASE("two sends to the same resolved bus dedup, last level wins") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 1.0},
                {"sends", {{{"bus", "bus-fx"}, {"level", 0.5}},
                           {{"bus", "bus-fx"}, {"level", 0.2}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    REQUIRE(member->sends.size() == 1);
    REQUIRE(member->sends.at(f.buses.resolve("bus-fx").ptr) == Catch::Approx(0.2f));
}

TEST_CASE("an unknown bus falls back to main instead of breaking the cue") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"sends", {{{"bus", "bus-ghost"}, {"level", 1.0}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(f.member()->sends.count(f.buses.resolve("main").ptr) == 1);
}

TEST_CASE("fade_in ramps the master from silence to the cue volume") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 0.8}};
    c.fade_in = spectra::FadeSpec{spectra::Ms{100}, {}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    REQUIRE(member->master == Catch::Approx(0.0f));
    inst->update(spectra::Ms{0});
    inst->update(spectra::Ms{100});
    REQUIRE(member->master == Catch::Approx(0.8f));
}

TEST_CASE("stop detaches the member from the bus") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    inst->stop();
    REQUIRE(f.obs.sources.back()->released);
    REQUIRE(f.obs.sources.back()->sends.empty());
}

TEST_CASE("the descriptor exposes sends and volume, not bus or matrix") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto d = type.descriptor();
    bool has_sends = false, has_volume = false, has_bus = false, has_matrix = false;
    for (auto& p : d.properties) {
        if (p.key == "sends") { has_sends = true; REQUIRE(p.kind == "sends"); }
        if (p.key == "volume") has_volume = true;
        if (p.key == "bus") has_bus = true;
        if (p.kind == "matrix") has_matrix = true;
    }
    REQUIRE(has_sends); REQUIRE(has_volume);
    REQUIRE_FALSE(has_bus); REQUIRE_FALSE(has_matrix);
}

TEST_CASE("default_params carry a single main send at unity and volume") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto j = type.default_params();
    REQUIRE(j["sends"].is_array());
    REQUIRE(j["sends"].size() == 1);
    REQUIRE(j["sends"][0]["bus"] == std::string(spectra::kMainBusId));
    REQUIRE(j["sends"][0]["level"] == 1.0);
    REQUIRE(j["volume"] == 1.0);
    REQUIRE(j["loop"] == false);
}

TEST_CASE("looping audio cue does not fire on_finished at a loop boundary") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params["play_count"] = 0;  // infinite loop
    CueTypeCallbacks cb;
    bool finished = false;
    cb.on_finished = [&] { finished = true; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    f.obs.end_media(f.member_handle());   // OBS would signal media_ended each loop
    REQUIRE_FALSE(finished);              // suppressed for looping cues
}

TEST_CASE("a looping audio cue with a region is vamping and can be devamped") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params["loop"] = true;                    // play_count 0
    c.params["loop_start_ms"] = 1000;
    c.params["loop_end_ms"] = 3000;
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(inst->vamping());
    inst->devamp();
    REQUIRE_FALSE(inst->vamping());
}

TEST_CASE("audio instance ramps the master across update ticks and freezes on pause") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto inst = type.create_instance(make_audio("a.wav"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto* member = f.member();
    member->master = 1.0f;

    inst->fade_to("volume", 0.0, spectra::Curve{}, std::chrono::milliseconds{100});

    inst->update(std::chrono::milliseconds{0});     // t=0
    REQUIRE(member->master == Catch::Approx(1.0f));
    inst->update(std::chrono::milliseconds{50});     // t=0.5 linear
    REQUIRE(member->master == Catch::Approx(0.5f).margin(0.01));

    inst->pause();
    inst->update(std::chrono::milliseconds{80});      // ignored: paused
    inst->resume();
    inst->update(std::chrono::milliseconds{130});      // reseat tick: no advance, t stays 0.5
    REQUIRE(member->master == Catch::Approx(0.5f).margin(0.01));
    inst->update(std::chrono::milliseconds{180});      // +50 active -> t=1.0
    REQUIRE(member->master == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("a fade out during the fade in starts from the level that is sounding") {
    // What PANIC, a stop with a fade out and a control cue all do.
    Cue c = make_audio("a.wav");
    c.params = {{"volume", 0.8}};
    c.fade_in = spectra::FadeSpec{spectra::Ms{1000}, {}};
    ClockedCue p(c);
    p.run(24);
    const std::size_t at = p.played();
    const double before = p.gain_at(at - 1);
    REQUIRE(before == Catch::Approx(0.41).margin(0.01));   // halfway up to 0.8

    p.inst->fade_to("volume", 0.0, spectra::Curve{}, spectra::Ms{1000});
    p.run(24);
    REQUIRE(p.gain_at(at) == Catch::Approx(before).margin(0.001));
    REQUIRE(p.gain_at(p.played() - 1) == Catch::Approx(before * (1.0 - 24 * 1024 / 48000.0)).margin(0.002));
}

TEST_CASE("a fade over a control fade starts from the level that is sounding") {
    ClockedCue p(make_audio("a.wav"));
    p.run(1);
    p.inst->fade_to("volume", 0.2, spectra::Curve{}, spectra::Ms{1000});
    p.run(12);
    const std::size_t at = p.played();
    const double before = p.gain_at(at - 1);
    p.inst->fade_to("volume", 1.0, spectra::Curve{}, spectra::Ms{1000});
    p.run(1);
    REQUIRE(p.gain_at(at) == Catch::Approx(before).margin(0.001));
}

TEST_CASE("a fade out before the first block of a fade in stays silent") {
    Cue c = make_audio("a.wav");
    c.fade_in = spectra::FadeSpec{spectra::Ms{1000}, {}};
    ClockedCue p(c);
    p.inst->fade_to("volume", 0.0, spectra::Curve{}, spectra::Ms{1000});
    p.run(2);
    REQUIRE(p.gain_at(1) == Catch::Approx(0.0).margin(0.0001));
    REQUIRE(p.gain_at(p.played() - 1) == Catch::Approx(0.0).margin(0.0001));
}

TEST_CASE("audio instance reports progress from media time") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    CueTypeCallbacks cb;
    double last_progress = -1; Ms last_pos{0};
    cb.on_progress = [&](double p, Ms pos) { last_progress = p; last_pos = pos; };
    f.obs.probe_table["a.wav"] = std::chrono::milliseconds{1000};
    auto inst = type.create_instance(make_audio("a.wav"), std::move(cb));
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.set_time(h, std::chrono::milliseconds{250});
    inst->update(std::chrono::milliseconds{10});
    REQUIRE(last_pos == std::chrono::milliseconds{250});
    REQUIRE(last_progress == Catch::Approx(0.25).margin(0.01));
}

TEST_CASE("a finite loop_count gives the cue a finite duration") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["a.wav"] = ms{10000};
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"loop_start_ms", 2000}, {"loop_end_ms", 6000}, {"loop_count", 3}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->duration() == ms{18000});   // 10000 + 2*4000
    c.params["loop_count"] = 0;
    REQUIRE(type.create_instance(c, {})->duration() == std::nullopt);
}

TEST_CASE("audio cue passes loop_count to the media source settings") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"loop_start_ms", 1000}, {"loop_end_ms", 3000}, {"loop_count", 4}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(f.member()->settings.loop_count == 4);
}

TEST_CASE("audio cue passes the in-point to the media source settings") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}, {"media_in_ms", 800}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(f.member()->settings.start_ms == Ms{800});
}

TEST_CASE("audio cue applies the in-point by pause-seek-resume") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}, {"media_in_ms", 900}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* m = f.member();
    REQUIRE(m->time == Ms{900});                 // landed on the in-point
    REQUIRE_FALSE(m->paused);                    // resumed, playing
    // The seek only happens between pause and resume (a mid-flight seek reaps).
    REQUIRE(m->media_ops == std::vector<std::string>{"pause", "seek", "resume"});
    inst->update(Ms{10});
    REQUIRE(m->media_ops.size() == 3);           // one-shot: update never re-seeks
}

TEST_CASE("audio descriptor exposes the media in-point; default params omit it") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto props = type.descriptor().properties;
    auto it = std::find_if(props.begin(), props.end(),
                           [](const auto& p) { return p.key == "media_in_ms"; });
    REQUIRE(it != props.end());
    REQUIRE(it->kind == "number");
    REQUIRE(it->extra.at("min") == 0);
    REQUIRE_FALSE(type.default_params().contains("media_in_ms"));   // absent = 0
}

TEST_CASE("no in-point means no pause/seek choreography") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(f.member()->media_ops.empty());
}

TEST_CASE("audio cue instance forwards seek to the backing source", "[audio_cue]") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue cue = make_audio("a.wav");
    cue.params["media_in_ms"] = 0;
    cue.params["sends"] = nlohmann::json::array({{{"bus", spectra::kMainBusId}, {"level", 1.0}}});

    auto inst = type.create_instance(cue, {});
    REQUIRE(inst->start());
    f.member()->media_ops.clear();            // ignore create/in-point ops

    inst->seek(std::chrono::milliseconds{2500});

    REQUIRE(f.member()->time == std::chrono::milliseconds{2500});
    REQUIRE(f.member()->media_ops ==
            std::vector<std::string>{"pause", "seek", "resume"});
}

TEST_CASE("finite play_count audio cue finishes after N passes") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params = {{"loop", false}, {"play_count", 3}};
    CueTypeCallbacks cb;
    int finished = 0;
    cb.on_finished = [&] { ++finished; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    auto h = f.member_handle();
    using ms = std::chrono::milliseconds;
    f.obs.end_media(h); inst->update(ms{0});   // pass 1
    f.obs.end_media(h); inst->update(ms{0});   // pass 2
    REQUIRE(finished == 0);
    f.obs.end_media(h); inst->update(ms{0});   // pass 3 -> finish
    REQUIRE(finished == 1);
}

TEST_CASE("infinite loop with in-point never finishes and reseats") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"media_in_ms", 300}};
    CueTypeCallbacks cb;
    int finished = 0;
    cb.on_finished = [&] { ++finished; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.end_media(h); inst->update(std::chrono::milliseconds{0});
    REQUIRE(finished == 0);
    REQUIRE(f.obs.rec(h)->time == std::chrono::milliseconds{300});
}

TEST_CASE("in-point past the media end marks the cue broken") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    f.obs.probe_table["a.wav"] = std::chrono::milliseconds{1000};
    Cue c = make_audio("a.wav");
    c.params = {{"media_in_ms", 1000}};   // == duration: no usable window
    auto inst = type.create_instance(c, {});
    REQUIRE_FALSE(inst->start());
}

TEST_CASE("infinite loop reports per-pass progress that resets each pass") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["a.wav"] = ms{1000};
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"media_in_ms", 200}};   // pass window = 1000-200 = 800
    CueTypeCallbacks cb;
    double last = -1;
    cb.on_progress = [&](double p, Ms) { last = p; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->duration() == std::nullopt);   // infinite: no finite total
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.set_time(h, ms{600});          // 400 into the pass
    inst->update(ms{10});
    REQUIRE(last == Catch::Approx(0.5).margin(0.02));    // 400/800
    f.obs.end_media(h); inst->update(ms{20});   // pass boundary -> reseat to in-point, played 0
    REQUIRE(last == Catch::Approx(0.0).margin(0.02));
}

TEST_CASE("finite loop_count progress is monotonic across region passes") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["a.wav"] = ms{10000};
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"loop_start_ms", 2000}, {"loop_end_ms", 6000}, {"loop_count", 2}};
    // duration_ = 10000 + (2-1)*(6000-2000) = 14000
    CueTypeCallbacks cb;
    std::vector<double> ps;
    cb.on_progress = [&](double p, Ms) { ps.push_back(p); };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->duration() == ms{14000});
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.set_time(h, ms{4000}); inst->update(ms{10});    // rep 1 mid  -> 4000/14000
    f.obs.set_time(h, ms{6100}); inst->update(ms{20});    // cross -> seek back, consumed 4000
    f.obs.set_time(h, ms{4000}); inst->update(ms{30});    // rep 2 mid  -> (4000+4000)/14000
    f.obs.set_time(h, ms{6100}); inst->update(ms{40});    // cross -> auto-devamp (no seek)
    f.obs.set_time(h, ms{10000}); inst->update(ms{50});   // tail end  -> 14000/14000
    REQUIRE(ps.size() == 5);
    for (size_t i = 1; i < ps.size(); ++i) REQUIRE(ps[i] >= ps[i - 1] - 0.001);   // non-decreasing
    REQUIRE(ps.front() == Catch::Approx(4000.0 / 14000.0).margin(0.02));
    REQUIRE(ps.back() == Catch::Approx(1.0).margin(0.02));
}

TEST_CASE("audio descriptor exposes loop_count gated on loop on") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto d = type.descriptor();
    auto it = std::find_if(d.properties.begin(), d.properties.end(),
                           [](const auto& p) { return p.key == "loop_count"; });
    REQUIRE(it != d.properties.end());
    REQUIRE(it->kind == "number");
    REQUIRE(it->extra.at("min") == 0);
    REQUIRE(it->extra.at("show_when").at("loop") == true);
}

TEST_CASE("audio descriptor exposes play_count gated on loop off") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto d = type.descriptor();
    auto it = std::find_if(d.properties.begin(), d.properties.end(),
                           [](const auto& p) { return p.key == "play_count"; });
    REQUIRE(it != d.properties.end());
    REQUIRE(it->kind == "number");
    REQUIRE(type.default_params()["play_count"] == 1);
}

TEST_CASE("audio cue passes fade_out and the file-end anchor to the media settings") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    f.obs.probe_table["a.wav"] = std::chrono::milliseconds{5000};
    Cue c = make_audio("a.wav");
    c.fade_out = spectra::FadeSpec{spectra::Ms{800}, {}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto& s = f.member()->settings;
    REQUIRE(s.fade_out_ms == std::chrono::milliseconds{800});
    REQUIRE(s.natural_end_ms == std::chrono::milliseconds{5000});
}

TEST_CASE("finite play_count progress is cumulative, not sawtooth") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["a.wav"] = ms{1000};
    Cue c = make_audio("a.wav");
    c.params = {{"loop", false}, {"play_count", 2}};   // duration_ = 2 x 1000 = 2000
    CueTypeCallbacks cb;
    double last = -1;
    cb.on_progress = [&](double p, Ms) { last = p; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.set_time(h, ms{500});          // half of pass 1
    inst->update(ms{10});
    REQUIRE(last == Catch::Approx(0.25).margin(0.02));    // (0 + 0.5)/2
    f.obs.end_media(h); inst->update(ms{20});   // pass 2 begins (restart resets time to 0)
    f.obs.set_time(h, ms{500});          // half of pass 2
    inst->update(ms{30});
    REQUIRE(last == Catch::Approx(0.75).margin(0.02));    // (1 + 0.5)/2
}

TEST_CASE("an audio cue at another speed counts playing time", "[audio_cue]") {
    using ms = std::chrono::milliseconds;
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    f.obs.probe_table["a.wav"] = ms{10000};
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}, {"rate", 2.0}, {"media_in_ms", 2000}};   // 4 s to listen to
    double prog = -1; ms pos{-1};
    spectra::CueTypeCallbacks cb;
    cb.on_progress = [&](double p, ms t) { prog = p; pos = t; };
    auto inst = type.create_instance(c, cb);
    REQUIRE(inst->start());
    inst->seek(ms{1000});                        // one second in is 2 s of the file
    REQUIRE(f.member()->time == ms{4000});
    inst->update(ms{0});
    REQUIRE(prog == Catch::Approx(0.25));
    REQUIRE(pos == ms{1000});
}

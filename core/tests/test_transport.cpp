// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>

#include <algorithm>

#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("direct trigger fires no next action and leaves the playhead", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    f.engine.select(a.id);
    f.engine.trigger(a.id, TriggerMode::direct);
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == a.id);
}

TEST_CASE("cue_progress carries the loop pass counters", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    std::vector<Event> progress;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_progress) progress.push_back(e);
    });
    f.engine.trigger(a.id);
    f.fake->created[0]->loops_done_v = 1;
    f.fake->created[0]->loops_total_v = 3;
    f.fake->created[0]->callbacks.on_progress(0.5, Ms{500});
    REQUIRE(progress.size() == 1);
    REQUIRE(progress[0].loops_done == 1);
    REQUIRE(progress[0].loops_total == 3);
}

TEST_CASE("cue_progress carries the real media position beside the monotonic one", "[transport]") {
    // position is monotonic (loop passes accumulate); media_pos is the real
    // in-relative playback position, so the waveform playhead can jump back.
    Fixture f;
    Cue& a = f.add_cue("1");
    std::vector<Event> progress;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_progress) progress.push_back(e);
    });
    f.engine.trigger(a.id);
    f.fake->created[0]->media_pos_v = Ms{700};
    f.fake->created[0]->callbacks.on_progress(0.5, Ms{4700});
    REQUIRE(progress.size() == 1);
    REQUIRE(progress[0].position == Ms{4700});
    REQUIRE(progress[0].media_pos == Ms{700});

    // An instance without a media position falls back to the monotonic one.
    f.fake->created[0]->media_pos_v = std::nullopt;
    f.fake->created[0]->callbacks.on_progress(0.6, Ms{5000});
    REQUIRE(progress[1].media_pos == Ms{5000});
}

TEST_CASE("panic fades every live instance then stops it", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.set_panic_fade(250ms);
    f.engine.trigger(a.id);
    f.engine.trigger(b.id);

    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.panic();

    REQUIRE(types.front() == EventType::panic);
    REQUIRE(f.fake->created[0]->fades.size() == 1);
    REQUIRE(f.fake->created[0]->fades[0].value == Catch::Approx(0.0));
    REQUIRE(f.fake->created[0]->stops == 0);
    f.step(250ms);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[1]->stops == 1);
    REQUIRE(f.engine.live_count(a.id) == 0);
    REQUIRE(f.engine.live_count(b.id) == 0);
}

TEST_CASE("panic with zero fade cuts immediately", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.set_panic_fade(0ms);
    f.engine.trigger(a.id);
    f.engine.panic();
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("global pause freezes waits and pauses media", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);

    f.engine.pause_all();
    REQUIRE(f.fake->created[0]->pauses == 1);
    f.step(1000ms);  // wall time passes; engine time is frozen
    REQUIRE(f.engine.live_count(b.id) == 0);

    f.engine.resume_all();
    REQUIRE(f.fake->created[0]->resumes == 1);
    f.step(100ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("pause and resume emit transport events", "[transport]") {
    Fixture f;
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.pause_all();
    f.engine.resume_all();
    REQUIRE(types == std::vector<EventType>{EventType::transport_paused,
                                            EventType::transport_resumed});
}

// Pause-all semantics (user decision, session 12): it pauses the cues that
// are running; it does not lock the transport. A GO fired afterwards starts a
// new cue that runs normally alongside the paused ones.
TEST_CASE("GO during global pause starts the new cue running", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.trigger(a.id);
    f.engine.pause_all();

    f.engine.select(b.id);
    f.engine.go();
    REQUIRE(f.engine.live_count(b.id) == 1);
    REQUIRE_FALSE(f.engine.is_paused(b.id));
    REQUIRE(f.fake->created[1]->pauses == 0);           // new cue is NOT paused
    REQUIRE(f.engine.is_paused(a.id));                  // old one stays paused
    REQUIRE(f.engine.snapshot().transport_paused);      // transport still reads paused
}

TEST_CASE("new cue's waits run normally during global pause", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    b.pre_wait = 100ms;
    f.engine.trigger(a.id);
    f.engine.pause_all();

    f.engine.trigger(b.id);
    REQUIRE(f.fake->created.size() == 1);               // b still pre-waiting
    f.step(100ms);
    REQUIRE(f.fake->created.size() == 2);               // b's pre-wait was NOT frozen
}

// Panic always works (user decision, session 12): paused cues hard-cut (their
// media is silent and their timers are suspended); running cues keep the fade.
TEST_CASE("panic during global pause hard-cuts paused cues", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.set_panic_fade(250ms);
    f.engine.trigger(a.id);
    f.engine.pause_all();

    f.engine.panic();
    REQUIRE(f.fake->created[0]->stops == 1);            // immediate, no fade wait
    f.step(0ms);                                        // tick reaps the stopped instance
    REQUIRE(f.engine.live_count(a.id) == 0);
}

TEST_CASE("panic fades running cues and hard-cuts paused ones together", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.set_panic_fade(250ms);
    f.engine.trigger(a.id);
    f.engine.pause_all();
    f.engine.trigger(b.id);                             // fired during pause: running

    f.engine.panic();
    REQUIRE(f.fake->created[0]->stops == 1);            // paused: hard cut
    REQUIRE(f.fake->created[1]->stops == 0);            // running: fading
    REQUIRE(f.fake->created[1]->fades.size() == 1);
    f.step(250ms);
    REQUIRE(f.fake->created[1]->stops == 1);            // fade completed
}

TEST_CASE("panic clears the transport pause state", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.engine.pause_all();

    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.panic();
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);
    REQUIRE(std::find(types.begin(), types.end(), EventType::transport_resumed) != types.end());
}

TEST_CASE("direct trigger fires no next action, keeps retrigger policy", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    a.retrigger = RetriggerPolicy::ignore;
    f.engine.select(a.id);

    f.engine.trigger(a.id, TriggerMode::direct);
    f.engine.trigger(a.id, TriggerMode::direct);        // ignore policy applies
    REQUIRE(f.fake->created.size() == 1);
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);            // no next action
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == a.id);  // no playhead move
}

TEST_CASE("per-cue pause freezes that instance's waits", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    f.step(50ms);

    f.engine.pause(a.id);
    REQUIRE(f.engine.is_paused(a.id));
    REQUIRE(f.fake->created[0]->pauses == 1);
    f.step(500ms);                                      // wall time passes
    REQUIRE(f.engine.live_count(b.id) == 0);            // post-wait frozen at 50ms left

    f.engine.resume(a.id);
    REQUIRE_FALSE(f.engine.is_paused(a.id));
    f.step(49ms);
    REQUIRE(f.engine.live_count(b.id) == 0);
    f.step(1ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("per-cue pause during pre-wait freezes the start", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.pre_wait = 100ms;
    f.engine.trigger(a.id);
    f.engine.pause(a.id);
    f.step(500ms);
    REQUIRE(f.fake->created.empty());
    f.engine.resume(a.id);
    f.step(100ms);
    REQUIRE(f.fake->created.size() == 1);
}

TEST_CASE("per-cue pause emits cue events", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.pause(a.id);
    f.engine.resume(a.id);
    REQUIRE(types == std::vector<EventType>{EventType::cue_paused, EventType::cue_resumed});
}

TEST_CASE("per-cue devamp reaches the instance and emits when vamping", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.fake->created[0]->vamping_flag = true;
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.devamp(a.id);
    REQUIRE(f.fake->created[0]->devamps == 1);
    REQUIRE(types == std::vector<EventType>{EventType::cue_devamped});
}

TEST_CASE("devamp on a non-vamping cue reaches the instance but emits nothing", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);                 // vamping_flag stays false
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.devamp(a.id);
    REQUIRE(f.fake->created[0]->devamps == 1);
    REQUIRE(types.empty());
}

TEST_CASE("devamp with no live instance is a no-op", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.devamp(a.id);                  // never triggered
    REQUIRE(f.fake->created.empty());
}

TEST_CASE("snapshot reports a vamping instance", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.fake->created[0]->vamping_flag = true;
    auto snap = f.engine.snapshot();
    auto it = std::find_if(snap.live.begin(), snap.live.end(),
                           [&](const LiveInfo& l) { return l.cue_id == a.id; });
    REQUIRE(it != snap.live.end());
    REQUIRE(it->vamping);
}

TEST_CASE("second panic during the panic fade hard-cuts", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.set_panic_fade(500ms);
    f.engine.trigger(a.id);
    f.engine.panic();
    REQUIRE(f.fake->created[0]->stops == 0);  // fading
    f.step(100ms);
    f.engine.panic();                         // second panic: cut now
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("cut_all stops everything at once, without a fade or a panic event", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.set_panic_fade(250ms);
    f.engine.trigger(a.id);
    f.engine.trigger(b.id);
    f.step(0ms);
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.cut_all();
    f.step(0ms);
    REQUIRE(f.engine.live_count(a.id) == 0);
    REQUIRE(f.engine.live_count(b.id) == 0);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[0]->fades.empty());
    REQUIRE(std::find(types.begin(), types.end(), EventType::panic) == types.end());
}

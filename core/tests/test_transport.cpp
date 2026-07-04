// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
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

TEST_CASE("preview fires no next action and leaves the playhead", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    f.engine.select(a.id);
    f.engine.preview(a.id);
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == a.id);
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

TEST_CASE("direct trigger (cart) fires no next action, keeps retrigger policy", "[transport]") {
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

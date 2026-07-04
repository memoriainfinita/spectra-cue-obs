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

TEST_CASE("pre-wait delays the actual start", "[sequencer]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.pre_wait = 100ms;
    f.engine.trigger(c.id);
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::pre_waiting});
    REQUIRE(f.fake->created.empty());
    f.step(99ms);
    REQUIRE(f.fake->created.empty());
    f.step(1ms);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::running});
}

TEST_CASE("trigger_after_postwait fires the next cue while this one still runs", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 200ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    f.step(199ms);
    REQUIRE(f.engine.live_count(b.id) == 0);
    f.step(1ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
    REQUIRE(f.engine.live_states(a.id) == std::vector<CueState>{CueState::running});
}

TEST_CASE("trigger_after_end fires the next cue when media finishes", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    f.engine.trigger(a.id);
    REQUIRE(f.engine.live_count(b.id) == 0);
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("select actions move the playhead without firing", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::select_after_end;
    f.engine.select(a.id);
    f.engine.go();  // playhead advances to b by GO itself
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b.id);
}

TEST_CASE("duration_override stops media and counts as end", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.duration_override = 500ms;
    a.next_action = NextAction::trigger_after_end;
    f.engine.trigger(a.id);
    f.step(499ms);
    // Still running just before the override elapses: media not yet stopped,
    // next cue not yet fired. (Checked here because the instance is reaped
    // the moment it ends, so its stop count cannot be read afterwards.)
    REQUIRE(f.fake->created[0]->stops == 0);
    REQUIRE(f.engine.live_count(b.id) == 0);
    f.step(1ms);
    // Override elapsed: media stopped and the cue counts as ended, so its
    // trigger_after_end fired b.
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("post_waiting state between end and post-wait", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.duration_override = 100ms;
    a.post_wait = 300ms;
    f.engine.trigger(a.id);
    f.step(100ms);
    REQUIRE(f.engine.live_states(a.id) == std::vector<CueState>{CueState::post_waiting});
    f.step(200ms);
    REQUIRE(f.engine.live_count(a.id) == 0);  // done and reaped
}

TEST_CASE("disarmed cue plays nothing but chains", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.armed = false;
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    REQUIRE(f.fake->created.empty());
    f.step(100ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("a stopped cue fires no next actions", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    f.step(200ms);
    REQUIRE(f.engine.live_count(b.id) == 0);
}

TEST_CASE("stop during pre-wait cancels the start", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.pre_wait = 100ms;
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    f.step(200ms);
    REQUIRE(f.fake->created.empty());
}

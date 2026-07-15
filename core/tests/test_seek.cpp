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
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("seek repositions a live leaf cue", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");                 // FakeCueType duration = 1000ms
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 400ms);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[0]->seeks[0] == 400ms);
}

TEST_CASE("seek clamps to [0, total]", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 5000ms);             // beyond 1000ms total
    REQUIRE(f.fake->created[0]->seeks.back() == 1000ms);
    f.engine.seek(a.id, Ms{-100});
    REQUIRE(f.fake->created[0]->seeks.back() == 0ms);
}

TEST_CASE("seek with indefinite duration is a no-op", "[seek]") {
    Fixture f;
    f.fake->instance_duration = std::nullopt;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 400ms);
    REQUIRE(f.fake->created[0]->seeks.empty());
}

TEST_CASE("seek hits every live instance of the cue", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.retrigger = RetriggerPolicy::new_instance;    // stack, don't restart in place
    f.engine.trigger(a.id, TriggerMode::direct);
    f.engine.trigger(a.id, TriggerMode::direct);
    REQUIRE(f.fake->created.size() == 2);
    f.engine.seek(a.id, 200ms);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[1]->seeks.size() == 1);
}

namespace {
Cue* build_timeline(Fixture& f, Ms child2_off) {
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("1.1", "fake"));   // window [0, 1000)
    Cue c2 = Cue::make("1.2", "fake");
    c2.pre_wait = child2_off;                          // window [off, off+1000)
    g.children.push_back(c2);
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    return &list->cues.back();
}
}  // namespace

TEST_CASE("seek a timeline group reconciles its children", "[seek]") {
    Fixture f;
    Cue* g = build_timeline(f, 2000ms);   // 1.1:[0,1000)  1.2:[2000,3000)
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);              // only 1.1 started

    f.engine.seek(g->id, 2500ms);          // 1.1 past, 1.2 in-window at 500
    f.step(0ms);                            // reap the stopped instances

    REQUIRE(f.engine.live_count(g->children[0].id) == 0);   // 1.1 stopped
    REQUIRE(f.engine.live_count(g->children[1].id) == 1);   // 1.2 running
    REQUIRE(f.fake->created.size() == 2);                   // 1.2 created on start
    REQUIRE(f.fake->created.back()->seeks.back() == 500ms);
}

TEST_CASE("seek backward reschedules a future child", "[seek]") {
    Fixture f;
    Cue* g = build_timeline(f, 2000ms);
    f.engine.trigger(g->id);
    f.engine.seek(g->id, 2500ms);
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->children[1].id) == 1);   // 1.2 running

    f.engine.seek(g->id, 0ms);             // back to start
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->children[0].id) == 1);   // 1.1 restarted
    auto st12 = f.engine.live_states(g->children[1].id);
    REQUIRE(st12.size() == 1);
    REQUIRE(st12[0] == CueState::pre_waiting);              // 1.2 future again

    f.step(2000ms);                                         // 1.2 fires at its offset
    REQUIRE(f.engine.live_states(g->children[1].id)[0] == CueState::running);
}

TEST_CASE("Load to Time arms a stopped leaf and GO starts from the offset", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.select(a.id);
    f.engine.seek(a.id, 400ms);            // no live instance -> arm
    REQUIRE(f.engine.live_count(a.id) == 0);
    f.engine.go();                          // fires the playhead cue (a)
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[0]->seeks[0] == 400ms);
}

TEST_CASE("Load to Time arms a stopped timeline group", "[seek]") {
    Fixture f;
    Cue* g = build_timeline(f, 2000ms);
    f.engine.select(g->id);
    f.engine.seek(g->id, 2500ms);          // arm at 2500
    REQUIRE(f.engine.live_count(g->id) == 0);
    f.engine.trigger(g->id);
    f.step(0ms);                            // reap the 1.1 started-then-stopped
    REQUIRE(f.engine.live_count(g->children[0].id) == 0);   // 1.1 past
    REQUIRE(f.engine.live_count(g->children[1].id) == 1);   // 1.2 in-window
    REQUIRE(f.fake->created.back()->seeks.back() == 500ms);
}

TEST_CASE("an indefinite timeline group is still seekable (arm + reconcile)", "[seek]") {
    Fixture f;
    f.fake->instance_duration = std::nullopt;   // a child with no length -> group total indefinite
    Cue* g = build_timeline(f, 2000ms);
    REQUIRE(f.engine.cue_duration(g->id) == std::nullopt);

    // Stopped: Load to Time arms (was a no-op before, blocked by the indefinite total).
    f.engine.select(g->id);
    f.engine.seek(g->id, 500ms);
    REQUIRE(f.engine.snapshot().armed_cue_id.has_value());
    REQUIRE(f.engine.snapshot().armed_position == 500ms);

    // Playing: repositioning reconciles children (1.1's window [0, inf) seeked to 500).
    f.engine.trigger(g->id);          // applies the armed 500 via seek_group
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->children[0].id) == 1);
    REQUIRE(f.fake->created[0]->seeks.back() == 500ms);
}

TEST_CASE("timeline group emits playhead position even when indefinite", "[seek]") {
    Fixture f;
    f.fake->instance_duration = std::nullopt;   // indefinite children -> indefinite group
    Cue* g = build_timeline(f, 2000ms);
    std::vector<Ms> positions;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_progress && e.cue_id == g->id)
            positions.push_back(e.position);
    });
    f.engine.trigger(g->id);
    f.step(500ms);
    REQUIRE_FALSE(positions.empty());   // total is null, but the playhead still ticks
    REQUIRE(positions.back() == 500ms);
}

TEST_CASE("snapshot exposes the armed offset and clears it on playhead move", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.select(a.id);
    f.engine.seek(a.id, 400ms);            // arm a (stopped)
    auto s1 = f.engine.snapshot();
    REQUIRE(s1.armed_cue_id.has_value());
    REQUIRE(*s1.armed_cue_id == a.id);
    REQUIRE(s1.armed_position == 400ms);
    f.engine.select(b.id);                  // move playhead -> clears
    REQUIRE_FALSE(f.engine.snapshot().armed_cue_id.has_value());
}

TEST_CASE("arming and clearing emit cue_armed", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    std::vector<std::pair<std::string, Ms>> events;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_armed) events.push_back({e.cue_id, e.position});
    });
    f.engine.select(a.id);
    f.engine.seek(a.id, 400ms);            // arm -> cue_armed{a, 400}
    REQUIRE(events.size() == 1);
    REQUIRE(events.back().first == a.id);
    REQUIRE(events.back().second == 400ms);
    f.engine.select(b.id);                  // clear -> cue_armed{"", 0}
    REQUIRE(events.size() == 2);
    REQUIRE(events.back().first.empty());
}

TEST_CASE("moving the playhead clears an armed offset", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.select(a.id);
    f.engine.seek(a.id, 400ms);            // arm a
    f.engine.select(b.id);                  // move playhead -> clears
    f.engine.select(a.id);
    f.engine.trigger(a.id);
    REQUIRE(f.fake->created[0]->seeks.empty());   // no armed seek applied
}

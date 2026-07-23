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
    Cue* add(const std::string& number, int choke) {
        Cue c = Cue::make(number, "fake");
        c.choke_group = choke;
        auto* list = engine.show().active_list();
        list->cues.push_back(c);
        return &list->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("triggering a cue chokes live cues in the same group", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    Cue* b = f.add("2", 1);
    f.engine.trigger(a->id);
    REQUIRE(f.engine.live_count(a->id) == 1);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // a was choked
    REQUIRE(f.engine.live_count(b->id) == 1);  // b is playing
}

TEST_CASE("choke ignores other groups and group 0", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    Cue* other = f.add("2", 2);
    Cue* none = f.add("3", 0);
    Cue* b = f.add("4", 1);
    f.engine.trigger(a->id);
    f.engine.trigger(other->id);
    f.engine.trigger(none->id);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 0);      // same group: choked
    REQUIRE(f.engine.live_count(other->id) == 1);  // group 2: untouched
    REQUIRE(f.engine.live_count(none->id) == 1);   // group 0: untouched
}

TEST_CASE("a cue never chokes itself", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    a->retrigger = RetriggerPolicy::new_instance;
    f.engine.trigger(a->id);
    f.engine.trigger(a->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 2);  // retrigger owns same-id, not choke
}

TEST_CASE("victim with fade_out lingers during the ramp, hard without it", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    a->fade_out = FadeSpec{100ms, Curve{}};
    Cue* b = f.add("2", 1);
    f.engine.trigger(a->id);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 1);  // still fading, not gone yet
    f.step(100ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // fade elapsed

    // sin fade_out: corte seco
    Cue* c = f.add("3", 2);
    Cue* d = f.add("4", 2);
    f.engine.trigger(c->id);
    f.engine.trigger(d->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(c->id) == 0);  // hard cut
}

TEST_CASE("choking a group hard-cuts its subtree", "[choke]") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    g.choke_group = 1;
    g.children.push_back(Cue::make("1.1", "fake"));
    g.children.push_back(Cue::make("1.2", "fake"));
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    Cue* group = &list->cues.back();
    // live_count keys on cue id (a generated "cue-..." string), NOT the number
    // "1.1"; capture the children ids from the stored copy.
    std::string child0 = group->children[0].id;
    std::string child1 = group->children[1].id;
    Cue* b = f.add("2", 1);

    f.engine.trigger(group->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(child0) == 1);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(group->id) == 0);  // group gone
    REQUIRE(f.engine.live_count(child0) == 0);      // child gone
    REQUIRE(f.engine.live_count(child1) == 0);      // child gone
}

TEST_CASE("choke cancels a victim still in pre-wait", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    a->pre_wait = 1000ms;
    Cue* b = f.add("2", 1);
    f.engine.trigger(a->id);
    REQUIRE(f.engine.live_count(a->id) == 1);  // scheduled, pre-waiting
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // cancelled before it started
    f.step(1000ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // the scheduled begin never fires
}

TEST_CASE("internal group sequencing does not choke siblings", "[choke]") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;   // children start together, internally
    g.children.push_back(Cue::make("1.1", "fake"));
    g.children.push_back(Cue::make("1.2", "fake"));
    g.children[0].choke_group = 1;
    g.children[1].choke_group = 1;        // same group, but not triggered directly
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    Cue* group = &list->cues.back();
    std::string child0 = group->children[0].id;
    std::string child1 = group->children[1].id;

    f.engine.trigger(group->id);          // group's own choke_group is 0
    f.step(0ms);
    REQUIRE(f.engine.live_count(child0) == 1);  // start_instance never chokes
    REQUIRE(f.engine.live_count(child1) == 1);  // both siblings coexist
}

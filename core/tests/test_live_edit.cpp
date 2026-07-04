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

TEST_CASE("edits apply on the next start, not to live instances", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.trigger(a.id);  // snapshot has next_action = do_nothing

    Cue edited = a;
    edited.next_action = NextAction::trigger_after_end;
    f.engine.update_cue(edited);

    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);  // old snapshot ruled
    f.step(0ms);

    f.engine.trigger(a.id);  // new start uses the edited cue
    f.fake->created[1]->finish();
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("update_cue emits show_edited", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    int edited_events = 0;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::show_edited) ++edited_events;
    });
    Cue edited = a;
    edited.name = "renamed";
    f.engine.update_cue(edited);
    REQUIRE(edited_events == 1);
    REQUIRE(f.engine.show().find_cue(a.id)->name == "renamed");
}

TEST_CASE("remove_cue stops instances first and erases", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    std::string id = a.id;
    f.engine.trigger(id);
    f.engine.remove_cue(id);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.show().find_cue(id) == nullptr);
    f.step(0ms);
    REQUIRE(f.engine.live_count(id) == 0);
}

TEST_CASE("removing the playhead cue moves the playhead forward", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    std::string b_id = b.id;  // remove_cue erases a, invalidating the b reference
    f.engine.select(a.id);
    f.engine.remove_cue(a.id);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b_id);
}

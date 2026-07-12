// SPDX-License-Identifier: GPL-3.0
#include <algorithm>
#include <memory>

#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/log.h>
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
    Cue& add_cue(const char* number, const char* type = "fake") {
        engine.show().active_list()->cues.push_back(Cue::make(number, type));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};

// A cue-type whose validity depends on target, to exercise revalidate_cue.
class PathValidatedType : public CueType {
public:
    std::string id() const override { return "pathval"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue& c) const override { return !c.target.empty(); }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
}  // namespace

TEST_CASE("a throwing cue-type breaks the cue but not the show", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.fake->throw_on_create = true;

    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });

    REQUIRE_NOTHROW(f.engine.trigger(a.id));
    REQUIRE(f.engine.is_broken(a.id));
    REQUIRE(std::count(types.begin(), types.end(), EventType::cue_broken) == 1);

    // the chain still continues
    f.fake->throw_on_create = false;
    f.step(100ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("start returning false breaks the cue, sequence continues", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    f.fake->start_result = false;
    f.fake->instance_duration = Ms{0};
    f.engine.trigger(a.id);
    REQUIRE(f.engine.is_broken(a.id));
    REQUIRE(f.engine.live_count(b.id) == 1);  // trigger_after_end fired on immediate end
}

TEST_CASE("validate_all marks and clears broken cues", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& u = f.add_cue("2", "no-such-type");
    Cue& fd = f.add_cue("3", "control");
    fd.target = "missing-cue-id";

    f.fake->valid = false;
    f.engine.validate_all();
    REQUIRE(f.engine.is_broken(a.id));
    REQUIRE(f.engine.is_broken(u.id));
    REQUIRE(f.engine.is_broken(fd.id));

    f.fake->valid = true;
    fd.target = a.id;
    f.engine.validate_all();
    REQUIRE_FALSE(f.engine.is_broken(a.id));
    REQUIRE(f.engine.is_broken(u.id));  // type still missing
    REQUIRE_FALSE(f.engine.is_broken(fd.id));
}

TEST_CASE("snapshot reflects live instances, playheads and broken cues", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& u = f.add_cue("2", "no-such-type");
    f.engine.select(a.id);
    f.engine.validate_all();
    f.engine.trigger(a.id);
    f.engine.pause(a.id);

    EngineSnapshot snap = f.engine.snapshot();
    REQUIRE(snap.live.size() == 1);
    REQUIRE(snap.live[0].cue_id == a.id);
    REQUIRE(snap.live[0].state == CueState::running);
    REQUIRE(snap.live[0].paused);
    REQUIRE(snap.active_list_id == f.engine.show().active_list_id);
    REQUIRE(snap.playheads.size() == 1);
    REQUIRE(snap.playheads[0].second == a.id);
    REQUIRE(snap.broken == std::vector<std::string>{u.id});
    REQUIRE_FALSE(snap.transport_paused);
    f.engine.pause_all();
    REQUIRE(f.engine.snapshot().transport_paused);
}

TEST_CASE("engine logs timestamped events", "[robustness]") {
    Fixture f;
    std::vector<std::string> lines;
    Logger logger([&](const std::string& l) { lines.push_back(l); });
    f.engine.set_logger(&logger);

    Cue& a = f.add_cue("1");
    f.step(123ms);
    f.engine.trigger(a.id);

    REQUIRE_FALSE(lines.empty());
    REQUIRE(lines[0].find("[123ms]") == 0);
    REQUIRE(lines[0].find("cue_started") != std::string::npos);
    REQUIRE(lines[0].find(a.id) != std::string::npos);
}

TEST_CASE("revalidate_cue clears and sets broken on target change", "[robustness]") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    registry.register_type(std::make_shared<PathValidatedType>());
    Engine engine{clock, registry, bus};

    Cue c = Cue::make("1", "pathval");
    c.id = "c1";                                   // empty target -> invalid
    engine.show().active_list()->cues.push_back(c);
    engine.validate_all();
    REQUIRE(engine.is_broken("c1"));

    engine.show().find_cue("c1")->target = "some/file.wav";
    engine.revalidate_cue("c1");
    REQUIRE_FALSE(engine.is_broken("c1"));

    engine.show().find_cue("c1")->target = "";
    engine.revalidate_cue("c1");
    REQUIRE(engine.is_broken("c1"));
}

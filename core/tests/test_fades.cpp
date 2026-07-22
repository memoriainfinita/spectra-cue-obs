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
    Cue& add_cue(const char* number, const char* type = "fake") {
        engine.show().active_list()->cues.push_back(Cue::make(number, type));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("curve json round-trip", "[fades]") {
    Curve c;
    c.shape = Curve::Shape::custom;
    c.points = {{0.0, 0.0}, {0.5, 1.0}, {1.0, 1.0}};
    Curve back = curve_from_json(curve_to_json(c));
    REQUIRE(back.shape == Curve::Shape::custom);
    REQUIRE(back.points == c.points);
    REQUIRE(curve_from_json(curve_to_json(Curve{})).shape == Curve::Shape::linear);
}

TEST_CASE("curve json accepts a plain shape string", "[fades]") {
    REQUIRE(curve_from_json(nlohmann::json("ease_in")).shape == Curve::Shape::ease_in);
    REQUIRE(curve_from_json(nlohmann::json("s_curve")).shape == Curve::Shape::s_curve);
    REQUIRE(curve_from_json(nlohmann::json("nonsense")).shape == Curve::Shape::linear);
}

TEST_CASE("fade cue fades every live instance of its target", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.retrigger = RetriggerPolicy::new_instance;
    Cue& fd = f.add_cue("2", "control");
    fd.target = a.id;
    fd.duration_override = 400ms;
    fd.params = {{"param", "volume"}, {"to", 0.1}, {"stop_target", false}};

    f.engine.trigger(a.id);
    f.engine.trigger(a.id);
    f.engine.trigger(fd.id);

    for (auto* inst : f.fake->created) {
        REQUIRE(inst->fades.size() == 1);
        REQUIRE(inst->fades[0].param == "volume");
        REQUIRE(inst->fades[0].value == Catch::Approx(0.1));
        REQUIRE(inst->fades[0].duration == 400ms);
    }
    REQUIRE(f.engine.live_count(fd.id) == 1);  // fade cue runs for its duration
    f.step(400ms);
    REQUIRE(f.engine.live_count(fd.id) == 0);
    REQUIRE(f.engine.live_count(a.id) == 2);   // stop_target false
}

TEST_CASE("fade cue with empty param uses the target type default", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& fd = f.add_cue("2", "control");
    fd.target = a.id;
    fd.duration_override = 100ms;
    fd.params = {{"param", ""}, {"to", 0.0}};
    f.engine.trigger(a.id);
    f.engine.trigger(fd.id);
    REQUIRE(f.fake->created[0]->fades[0].param == "volume");  // FakeCueType default_fade_param
}

TEST_CASE("stop_target stops the target when the fade ends", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& fd = f.add_cue("2", "control");
    fd.target = a.id;
    fd.duration_override = 200ms;
    fd.params = {{"param", "volume"}, {"to", 0.0}, {"stop_target", true}};
    f.engine.trigger(a.id);
    f.engine.trigger(fd.id);
    f.step(200ms);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.live_count(a.id) == 0);
}

TEST_CASE("fade cue with no live target finishes immediately", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& fd = f.add_cue("2", "control");
    fd.target = a.id;
    fd.duration_override = 200ms;
    fd.params = {{"param", "volume"}, {"to", 0.0}};
    f.engine.trigger(fd.id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(fd.id) == 0);
}

TEST_CASE("control cue actions drive the target transport", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& ctl = f.add_cue("2", "control");
    ctl.target = a.id;

    SECTION("stop stops the target and the control cue ends at once") {
        f.engine.trigger(a.id);
        ctl.params = {{"action", "stop"}};
        f.engine.trigger(ctl.id);
        f.step(Ms{0});
        REQUIRE(f.engine.live_count(a.id) == 0);
        REQUIRE(f.engine.live_count(ctl.id) == 0);
    }
    SECTION("start fires the target out of sequence") {
        f.engine.select(a.id);
        ctl.params = {{"action", "start"}};
        f.engine.trigger(ctl.id);
        f.step(Ms{0});
        REQUIRE(f.engine.live_count(a.id) == 1);
        REQUIRE(f.engine.live_count(ctl.id) == 0);
        REQUIRE(f.engine.show().active_list()->playhead_cue_id == a.id);
        // No duration on the control cue: the target starts as configured.
        REQUIRE_FALSE(f.fake->last_cue.fade_in.has_value());
    }
    SECTION("start with a duration forces a fade-in on the target") {
        ctl.params = {{"action", "start"}, {"curve", "ease_in"}};
        ctl.duration_override = Ms{1500};
        f.engine.trigger(ctl.id);
        f.step(Ms{0});
        REQUIRE(f.engine.live_count(a.id) == 1);
        REQUIRE(f.fake->last_cue.fade_in.has_value());
        REQUIRE(f.fake->last_cue.fade_in->duration == Ms{1500});
        REQUIRE(f.fake->last_cue.fade_in->curve.shape == Curve::Shape::ease_in);
        // The forced fade lives on the instance snapshot only, never the show.
        REQUIRE_FALSE(f.engine.show().find_cue(a.id)->fade_in.has_value());
    }
    SECTION("pause and resume act on the target") {
        f.engine.trigger(a.id);
        ctl.params = {{"action", "pause"}};
        f.engine.trigger(ctl.id);
        REQUIRE(f.engine.is_paused(a.id));
        ctl.params = {{"action", "resume"}};
        f.engine.trigger(ctl.id);
        REQUIRE_FALSE(f.engine.is_paused(a.id));
    }
    SECTION("devamp leaves the target loop and the control cue ends at once") {
        f.engine.trigger(a.id);
        ctl.params = {{"action", "devamp"}};
        f.engine.trigger(ctl.id);
        f.step(Ms{0});
        REQUIRE(f.fake->created[0]->devamps == 1);
        REQUIRE(f.engine.live_count(ctl.id) == 0);
    }
}

TEST_CASE("stop with fade_out ramps then stops", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.fade_out = FadeSpec{300ms, Curve{}};
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    REQUIRE(f.fake->created[0]->stops == 0);  // still ramping
    REQUIRE(f.fake->created[0]->fades.size() == 1);
    REQUIRE(f.fake->created[0]->fades[0].value == Catch::Approx(0.0));
    f.step(300ms);
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("second stop during fade-out stops immediately", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.fade_out = FadeSpec{300ms, Curve{}};
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    f.engine.stop(a.id);
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("retrigger restart hard-cuts, ignoring fade_out", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.fade_out = FadeSpec{300ms, Curve{}};
    a.retrigger = RetriggerPolicy::restart;
    f.engine.trigger(a.id);
    f.engine.trigger(a.id);  // restart: old instance cut immediately, no ramp
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[0]->fades.empty());
    f.step(0ms);
    REQUIRE(f.engine.live_count(a.id) == 1);
}

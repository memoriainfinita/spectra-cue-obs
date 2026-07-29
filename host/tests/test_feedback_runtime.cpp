// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/cue_type.h>
#include <spectra_host/feedback.h>
#include "fake_midi_sender.h"

using namespace spectra;
using namespace spectra::host;

namespace {
// Minimal always-running cue-type so live_count(cue) > 0 after a trigger.
struct HoldInstance : CueInstance {
    bool start() override { return true; }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const Curve&, Ms) override {}
    std::optional<Ms> duration() const override { return std::nullopt; }
};
struct HoldCueType : CueType {
    std::string id() const override { return "hold"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    nlohmann::json default_params() const override { return nlohmann::json::object(); }
    std::optional<Ms> duration_of(const Cue&) const override { return std::nullopt; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return std::make_unique<HoldInstance>();
    }
};
struct Fx {
    class Clk : public Clock { public: Ms now() const override { return t; } Ms t{0}; } clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
};
}  // namespace

TEST_CASE("resolve_button_cue finds the cell's cue in the active set", "[fb_rt]") {
    Show s;
    ButtonSet set; set.id = "s1";
    ButtonSlot slot; slot.page = 0; slot.row = 1; slot.col = 2; slot.cue_ref = "c9";
    set.layout.push_back(slot);
    s.button_sets.push_back(set);
    s.active_set_id = "s1";
    REQUIRE(resolve_button_cue(s, 0, 1, 2) == "c9");
    REQUIRE(resolve_button_cue(s, 0, 0, 0) == "");
}

TEST_CASE("feedback_active: transport reflects pause state", "[fb_rt]") {
    Fx f;
    REQUIRE_FALSE(feedback_active(f.engine, FeedbackState{"transport", {{"op","pause"}}}));
    f.engine.pause_all();
    REQUIRE(feedback_active(f.engine, FeedbackState{"transport", {{"op","pause"}}}));
}

TEST_CASE("feedback_active: cue reflects a live instance", "[fb_rt]") {
    Fx f;
    f.registry.register_type(std::make_shared<HoldCueType>());
    Cue c = Cue::make("1", "hold");           // factory; the HoldCueType stays live
    c.id = "c9";
    f.engine.show().active_list()->cues.push_back(c);   // default show has an active list
    f.engine.trigger("c9", TriggerMode::direct);        // start an instance now
    f.engine.tick();
    REQUIRE(feedback_active(f.engine, FeedbackState{"cue", {{"cue_id","c9"}}}));
}

TEST_CASE("FeedbackDriver: reevaluate sends on transition and dedupes", "[fb_rt][driver]") {
    Fx f;
    FakeMidiSender midi;
    midi.set_destinations({{"m1","Pad","Port A"}});
    FeedbackDriver drv{midi};   // test-only ctor: no bus/thread, call reevaluate directly

    FeedbackBinding b;
    b.id = "fb1"; b.state = FeedbackState{"transport", {{"op","pause"}}};
    b.output = FeedbackOutput{"m1","note_on",1,40,127,0};
    f.engine.show().feedback.push_back(b);

    drv.reevaluate(f.engine, true);           // initial: transport not paused -> off (velocity 0)
    REQUIRE(midi.sent.size() == 1);
    REQUIRE(midi.sent.back()["bytes"][2] == 0);
    drv.reevaluate(f.engine, false);          // no change -> no send
    REQUIRE(midi.sent.size() == 1);
    f.engine.pause_all();
    drv.reevaluate(f.engine, false);          // now paused -> on (velocity 127)
    REQUIRE(midi.sent.size() == 2);
    REQUIRE(midi.sent.back()["bytes"][2] == 127);
}

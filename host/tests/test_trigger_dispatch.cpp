// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <filesystem>
#include <spectra/engine.h>          // pulls in Clock, CueTypeRegistry, EventBus, Show
#include <spectra_host/bridge_commands.h>
#include <spectra_host/trigger_dispatch.h>

using namespace spectra;
using namespace spectra::host;

namespace {
struct TrigFixture {
    class Clk : public Clock { public: Ms now() const override { return t; } Ms t{0}; } clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
    SessionState session;
    BridgeContext ctx{engine, nullptr, &session, nullptr};
};

TriggerBinding note_action(int note, TriggerAction a) {
    TriggerBinding b;
    b.id = "b" + std::to_string(note);
    b.source = TriggerSource{"midi_note", 1, note, ""};
    b.action = std::move(a);
    return b;
}
}  // namespace

TEST_CASE("source_matches: midi by channel+number, osc by address", "[trigger]") {
    REQUIRE(source_matches(TriggerSource{"midi_note",1,60,""}, TriggerSource{"midi_note",1,60,""}));
    REQUIRE_FALSE(source_matches(TriggerSource{"midi_note",1,60,""}, TriggerSource{"midi_note",2,60,""}));
    REQUIRE_FALSE(source_matches(TriggerSource{"midi_note",1,60,""}, TriggerSource{"midi_cc",1,60,""}));
    REQUIRE(source_matches(TriggerSource{"osc",0,0,"/go"}, TriggerSource{"osc",0,0,"/go"}));
    REQUIRE_FALSE(source_matches(TriggerSource{"osc",0,0,"/go"}, TriggerSource{"osc",0,0,"/stop"}));
}

TEST_CASE("action_to_command translates each kind", "[trigger]") {
    REQUIRE(action_to_command(TriggerAction{"transport",{{"op","panic"}}})["cmd"] == "panic");
    auto cue = action_to_command(TriggerAction{"cue",{{"cue_id","c1"},{"mode","select"}}});
    REQUIRE(cue["cmd"] == "select"); REQUIRE(cue["cue_id"] == "c1");
    auto go = action_to_command(TriggerAction{"cue",{{"cue_id","c1"},{"mode","go"}}});
    REQUIRE(go["cmd"] == "play_cue");
    auto btn = action_to_command(TriggerAction{"action_button",{{"page",0},{"row",1},{"col",2}}});
    REQUIRE(btn["cmd"] == "press_button"); REQUIRE(btn["row"] == 1);
    auto cmd = action_to_command(TriggerAction{"command",{{"command","edit_cue"},{"args",{{"x",1}}}}});
    REQUIRE(cmd["cmd"] == "edit_cue"); REQUIRE(cmd["x"] == 1);
}

TEST_CASE("dispatch runs matching enabled bindings, skips disabled", "[trigger]") {
    TrigFixture f;
    f.engine.show().triggers.push_back(note_action(60, TriggerAction{"transport",{{"op","pause"}}}));
    auto off = note_action(60, TriggerAction{"transport",{{"op","resume"}}});
    off.id = "off"; off.enabled = false;
    f.engine.show().triggers.push_back(off);

    InboundMessage m; m.source = TriggerSource{"midi_note",1,60,""}; m.value = 100;
    dispatch_trigger(f.ctx, m);
    REQUIRE(f.engine.snapshot().transport_paused);   // pause ran; disabled resume did not
}

TEST_CASE("cc dispatches only on rising cross of 64", "[trigger]") {
    TrigFixture f;
    TriggerBinding b;
    b.id = "cc"; b.source = TriggerSource{"midi_cc",1,7,""};
    b.action = TriggerAction{"transport",{{"op","pause"}}};
    f.engine.show().triggers.push_back(b);

    InboundMessage low;  low.source = b.source;  low.value = 10;
    InboundMessage high; high.source = b.source; high.value = 100;
    dispatch_trigger(f.ctx, low);
    REQUIRE(f.session.cc_last["1:7"] == 10);
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);   // no cross yet
    dispatch_trigger(f.ctx, high);
    REQUIRE(f.session.cc_last["1:7"] == 100);
    REQUIRE(f.engine.snapshot().transport_paused);         // rising cross fired pause
}

TEST_CASE("learn captures and does not dispatch", "[trigger]") {
    TrigFixture f;
    f.session.learning = true;
    f.engine.show().triggers.push_back(note_action(60, TriggerAction{"transport",{{"op","pause"}}}));

    InboundMessage m; m.source = TriggerSource{"midi_note",1,60,""}; m.value = 77;
    dispatch_trigger(f.ctx, m);
    REQUIRE(f.session.last_captured.has_value());
    REQUIRE(f.session.last_captured->source.number == 60);
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);   // captured, not dispatched
}

TEST_CASE("network command action is gated; local one runs", "[trigger]") {
    TrigFixture f;
    f.engine.load_show(Show{});   // a loaded show so save_show has something to write
    auto tmp = std::filesystem::temp_directory_path() / "spectra_gate_test.spectra";
    std::error_code ec; std::filesystem::remove(tmp, ec);
    TriggerBinding b;
    b.id = "sv"; b.source = TriggerSource{"osc",0,0,"/save"};
    b.action = TriggerAction{"command", {{"command","save_show"},{"args",{{"path", tmp.string()}}}}};
    f.engine.show().triggers.push_back(b);

    InboundMessage net; net.source = b.source; net.from_loopback = false;
    dispatch_trigger(f.ctx, net);
    REQUIRE_FALSE(std::filesystem::exists(tmp));   // gated: not saved
    InboundMessage loc; loc.source = b.source; loc.from_loopback = true;
    dispatch_trigger(f.ctx, loc);
    REQUIRE(std::filesystem::exists(tmp));         // local: saved
    std::filesystem::remove(tmp, ec);
}

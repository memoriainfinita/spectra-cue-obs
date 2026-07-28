// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>
#include <spectra/commands.h>

using namespace spectra;

TEST_CASE("trigger bindings round-trip through show json", "[trigger]") {
    Show s;
    TriggerBinding b;
    b.id = "t1";
    b.enabled = true;
    b.source = TriggerSource{"midi_note", 1, 60, ""};
    b.action = TriggerAction{"transport", {{"op", "go"}}};
    s.triggers.push_back(b);

    TriggerBinding b2;
    b2.id = "t2";
    b2.source = TriggerSource{"osc", 0, 0, "/spectra/go"};
    b2.action = TriggerAction{"cue", {{"cue_id", "c9"}, {"mode", "select"}}};
    s.triggers.push_back(b2);

    nlohmann::json j = show_to_json(s);
    REQUIRE(j["triggers"].size() == 2);
    REQUIRE(j["triggers"][0]["source"]["kind"] == "midi_note");
    REQUIRE(j["triggers"][0]["source"]["number"] == 60);
    REQUIRE(j["triggers"][0]["action"]["kind"] == "transport");
    REQUIRE(j["triggers"][1]["source"]["address"] == "/spectra/go");

    ShowParseResult r = show_from_json(j);
    REQUIRE(r.ok);
    Show back = r.show;
    REQUIRE(back.triggers.size() == 2);
    TriggerBinding* f = back.find_trigger("t1");
    REQUIRE(f != nullptr);
    REQUIRE(f->source.channel == 1);
    REQUIRE(f->action.params["op"] == "go");
    REQUIRE(back.find_trigger("t2")->source.address == "/spectra/go");
    REQUIRE(back.find_trigger("nope") == nullptr);
}

TEST_CASE("a show with no triggers key loads as empty", "[trigger]") {
    ShowParseResult r = show_from_json(nlohmann::json{{"format_version", 1}});
    REQUIRE(r.ok);
    REQUIRE(r.show.triggers.empty());
}

TEST_CASE("add/edit/remove trigger commands with undo", "[trigger]") {
    Show s;
    TriggerBinding b;
    b.id = "t1";
    b.source = TriggerSource{"midi_note", 1, 60, ""};
    b.action = TriggerAction{"transport", {{"op", "go"}}};

    AddTriggerCommand add(b);
    add.apply(s);
    REQUIRE(s.triggers.size() == 1);

    TriggerBinding after = b;
    after.action.params = {{"op", "panic"}};
    EditTriggerCommand edit(b, after);
    edit.apply(s);
    REQUIRE(s.find_trigger("t1")->action.params["op"] == "panic");
    edit.revert(s);
    REQUIRE(s.find_trigger("t1")->action.params["op"] == "go");

    RemoveTriggerCommand rm("t1");
    rm.apply(s);
    REQUIRE(s.find_trigger("t1") == nullptr);
    rm.revert(s);
    REQUIRE(s.find_trigger("t1") != nullptr);
    REQUIRE(s.find_trigger("t1")->source.number == 60);
}

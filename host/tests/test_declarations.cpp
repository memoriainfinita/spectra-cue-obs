// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>

#include <spectra_host/declarations.h>
#include <spectra_host/trigger_dispatch.h>   // action_to_command, for the anti-drift case

using namespace spectra::host;

namespace {

DeclaredTrigger trig(const std::string& plugin, const std::string& id,
                     const std::string& kind = "midi_note", int number = 60) {
    DeclaredTrigger t;
    t.plugin = plugin;
    t.id = id;
    t.source = spectra::TriggerSource{kind, 1, number, {}};
    t.action = spectra::TriggerAction{"transport", nlohmann::json{{"op", "go"}}};
    return t;
}

DeclaredFeedback fb(const std::string& plugin, const std::string& id) {
    DeclaredFeedback f;
    f.plugin = plugin;
    f.id = id;
    f.state = spectra::FeedbackState{"transport", nlohmann::json{{"op", "pause"}}};
    f.port = "loopMIDI Port";
    return f;
}

}  // namespace

TEST_CASE("DeclarationTable: the same (plugin, id) is overwritten, not appended") {
    DeclarationTable t;
    REQUIRE(t.set_trigger(trig("a", "one", "midi_note", 60)));
    REQUIRE(t.set_trigger(trig("a", "one", "midi_note", 72)));

    // Two panels running the same plugin both call activate, and dispatch_trigger
    // applies every binding that matches: appending would be two GOs per note.
    REQUIRE(t.triggers().size() == 1);
    REQUIRE(t.triggers()[0].source.number == 72);
}

TEST_CASE("DeclarationTable: the same id under two plugins is two entries") {
    DeclarationTable t;
    REQUIRE(t.set_trigger(trig("a", "one")));
    REQUIRE(t.set_trigger(trig("b", "one")));
    REQUIRE(t.triggers().size() == 2);
}

TEST_CASE("DeclarationTable: triggers and feedback share the id space per plugin") {
    DeclarationTable t;
    REQUIRE(t.set_trigger(trig("a", "same")));
    REQUIRE(t.set_feedback(fb("a", "same")));
    // undeclare takes one id, so the two kinds cannot both answer to it.
    REQUIRE(t.triggers().empty());
    REQUIRE(t.feedback().size() == 1);
}

TEST_CASE("DeclarationTable: remove_plugin leaves the other plugin alone") {
    DeclarationTable t;
    REQUIRE(t.set_trigger(trig("a", "one")));
    REQUIRE(t.set_feedback(fb("a", "two")));
    REQUIRE(t.set_trigger(trig("b", "one")));

    t.remove_plugin("a");
    REQUIRE(t.triggers().size() == 1);
    REQUIRE(t.triggers()[0].plugin == "b");
    REQUIRE(t.feedback().empty());
}

TEST_CASE("DeclarationTable: remove takes either kind by id") {
    DeclarationTable t;
    REQUIRE(t.set_trigger(trig("a", "one")));
    REQUIRE(t.set_feedback(fb("a", "two")));

    REQUIRE(t.remove("a", "two"));
    REQUIRE(t.feedback().empty());
    REQUIRE(t.triggers().size() == 1);
    REQUIRE_FALSE(t.remove("a", "nope"));
}

TEST_CASE("DeclarationTable: the cap refuses new entries and keeps the table intact") {
    DeclarationTable t;
    for (std::size_t i = 0; i < kMaxDeclarationsPerPlugin; ++i)
        REQUIRE(t.set_trigger(trig("a", "id" + std::to_string(i))));

    REQUIRE(t.count_for("a") == kMaxDeclarationsPerPlugin);
    REQUIRE_FALSE(t.set_trigger(trig("a", "one-too-many")));
    REQUIRE(t.count_for("a") == kMaxDeclarationsPerPlugin);

    // Overwriting an existing id still works at the cap: otherwise a plugin that
    // filled it could never correct one of its own declarations.
    REQUIRE(t.set_trigger(trig("a", "id0", "midi_note", 99)));
    REQUIRE(t.count_for("a") == kMaxDeclarationsPerPlugin);

    // The cap is per plugin, not global.
    REQUIRE(t.set_trigger(trig("b", "one")));
}

TEST_CASE("DeclarationTable: the cap counts both kinds together") {
    DeclarationTable t;
    for (std::size_t i = 0; i < kMaxDeclarationsPerPlugin; ++i)
        REQUIRE(t.set_feedback(fb("a", "id" + std::to_string(i))));
    REQUIRE_FALSE(t.set_trigger(trig("a", "extra")));
}

TEST_CASE("declaration_key namespaces by plugin") {
    // FeedbackDriver caches by binding id, and the show's bindings live in the
    // same map: an un-namespaced plugin id would steal a show binding's entry.
    REQUIRE(declaration_key("shot-log", "cue-lamp") == "shot-log:cue-lamp");
}

TEST_CASE("trigger_source_kind_valid accepts only what source_matches can match") {
    REQUIRE(trigger_source_kind_valid("midi_note"));
    REQUIRE(trigger_source_kind_valid("midi_cc"));
    REQUIRE(trigger_source_kind_valid("midi_pc"));
    REQUIRE(trigger_source_kind_valid("osc"));
    REQUIRE_FALSE(trigger_source_kind_valid(""));
    REQUIRE_FALSE(trigger_source_kind_valid("note"));
    REQUIRE_FALSE(trigger_source_kind_valid("MIDI_NOTE"));
}

TEST_CASE("feedback_state_kind_valid accepts only what feedback_active understands") {
    REQUIRE(feedback_state_kind_valid("cue"));
    REQUIRE(feedback_state_kind_valid("transport"));
    REQUIRE(feedback_state_kind_valid("action_button"));
    REQUIRE_FALSE(feedback_state_kind_valid(""));
    REQUIRE_FALSE(feedback_state_kind_valid("bus"));
}

TEST_CASE("every action kind the validator accepts produces a runnable command") {
    // The property that matters, and the reason this test is here rather than a
    // comment: a kind blessed at the door that action_to_command then renders as
    // an empty cmd is a declaration accepted and silently dead, which is exactly
    // the failure the validation exists to prevent -- one layer up.
    struct Case { const char* kind; nlohmann::json params; };
    const Case cases[] = {
        {"transport", {{"op", "go"}}},
        {"cue", {{"cue_id", "c1"}}},
        {"action_button", {{"page", 0}, {"row", 1}, {"col", 2}}},
        {"command", {{"command", "go"}}},
    };
    for (const Case& c : cases) {
        REQUIRE(trigger_action_kind_valid(c.kind));
        nlohmann::json body = action_to_command(spectra::TriggerAction{c.kind, c.params});
        INFO("kind: " << c.kind);
        REQUIRE(body.value("cmd", std::string()) != "");
    }

    REQUIRE_FALSE(trigger_action_kind_valid("wait"));
    REQUIRE_FALSE(trigger_action_kind_valid(""));
    REQUIRE(action_to_command(spectra::TriggerAction{"wait", nlohmann::json::object()}).empty());
}

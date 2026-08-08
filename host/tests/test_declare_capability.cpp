// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>

#include <vector>

#include <spectra_host/declare_capability.h>

using namespace spectra::host;

namespace {

// Runs the job at once: the real one hops to the engine thread, and a test that
// waited for a thread would be measuring a scheduler.
DeclareCapability::EnginePost immediate() {
    return [](std::function<void()> job) { job(); };
}

CapabilityCall make(const std::string& method, nlohmann::json args,
                    const std::string& plugin = "plug-a") {
    CapabilityCall c;
    c.client = "client-1";
    c.plugin = plugin;
    c.capability = "declare";
    c.method = method;
    c.args = std::move(args);
    return c;
}

nlohmann::json good_trigger(const std::string& id = "one") {
    return {{"id", id},
            {"source", {{"kind", "midi_note"}, {"channel", 1}, {"number", 60}}},
            {"action", {{"kind", "transport"}, {"params", {{"op", "go"}}}}}};
}

nlohmann::json good_feedback(const std::string& id = "lamp") {
    return {{"id", id},
            {"state", {{"kind", "transport"}, {"params", {{"op", "pause"}}}}},
            {"port", "loopMIDI Port"},
            {"type", "note_on"},
            {"channel", 2},
            {"number", 40}};
}

}  // namespace

TEST_CASE("declare.trigger lands in the table under (plugin, id)") {
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());

    CapabilityResult r = cap.call(make("trigger", good_trigger()));
    REQUIRE(r.ok);
    REQUIRE(table.triggers().size() == 1);
    REQUIRE(table.triggers()[0].plugin == "plug-a");
    REQUIRE(table.triggers()[0].id == "one");
    REQUIRE(table.triggers()[0].source.number == 60);
    REQUIRE(table.triggers()[0].action.kind == "transport");
}

TEST_CASE("declare.feedback carries the port name, not a destination id") {
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());

    REQUIRE(cap.call(make("feedback", good_feedback())).ok);
    REQUIRE(table.feedback().size() == 1);
    REQUIRE(table.feedback()[0].port == "loopMIDI Port");
    REQUIRE(table.feedback()[0].channel == 2);
    REQUIRE(table.feedback()[0].state.kind == "transport");
}

TEST_CASE("declare rejects a body it cannot run, naming the field") {
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());

    SECTION("no id") {
        nlohmann::json a = good_trigger();
        a.erase("id");
        CapabilityResult r = cap.call(make("trigger", a));
        REQUIRE_FALSE(r.ok);
        REQUIRE(r.error == kErrBadArgs);
    }
    SECTION("unknown source kind") {
        nlohmann::json a = good_trigger();
        a["source"]["kind"] = "note";
        REQUIRE_FALSE(cap.call(make("trigger", a)).ok);
    }
    SECTION("unknown action kind") {
        nlohmann::json a = good_trigger();
        a["action"]["kind"] = "wait";
        REQUIRE_FALSE(cap.call(make("trigger", a)).ok);
    }
    SECTION("an action kind that is valid but renders an empty command") {
        // "command" passes trigger_action_kind_valid and still yields an empty
        // cmd with no command param, which dispatch_trigger drops on
        // cmd.empty(). Caught here or it is a declaration accepted at the door
        // and silently dead at the show.
        nlohmann::json a = good_trigger();
        a["action"] = {{"kind", "command"}, {"params", nlohmann::json::object()}};
        REQUIRE_FALSE(cap.call(make("trigger", a)).ok);
    }
    SECTION("unknown feedback state kind") {
        nlohmann::json a = good_feedback();
        a["state"]["kind"] = "bus";
        REQUIRE_FALSE(cap.call(make("feedback", a)).ok);
    }
    SECTION("feedback with no port") {
        nlohmann::json a = good_feedback();
        a["port"] = "";
        REQUIRE_FALSE(cap.call(make("feedback", a)).ok);
    }
    SECTION("feedback with an unsendable message type") {
        nlohmann::json a = good_feedback();
        a["type"] = "sysex";
        REQUIRE_FALSE(cap.call(make("feedback", a)).ok);
    }

    REQUIRE(table.triggers().empty());
    REQUIRE(table.feedback().empty());
}

TEST_CASE("declare refuses past the cap with too_large") {
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());

    for (std::size_t i = 0; i < kMaxDeclarationsPerPlugin; ++i)
        REQUIRE(cap.call(make("trigger", good_trigger("id" + std::to_string(i)))).ok);

    CapabilityResult r = cap.call(make("trigger", good_trigger("one-too-many")));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == kErrTooLarge);
}

TEST_CASE("declare.undeclare removes one, and says so when there was nothing") {
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());
    REQUIRE(cap.call(make("trigger", good_trigger())).ok);

    REQUIRE(cap.call(make("undeclare", {{"id", "one"}})).ok);
    REQUIRE(table.triggers().empty());

    CapabilityResult r = cap.call(make("undeclare", {{"id", "one"}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == kErrNotFound);
}

TEST_CASE("declare answers unknown_method") {
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());
    CapabilityResult r = cap.call(make("listen", nlohmann::json::object()));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == kErrUnknownMethod);
}

TEST_CASE("a panel leaving does not take declarations with it") {
    // The point of the whole axis: release on the client axis is what the
    // presence timer calls when a panel's stream goes quiet, and a declaration
    // exists precisely to outlive that.
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());
    REQUIRE(cap.call(make("trigger", good_trigger())).ok);
    REQUIRE(cap.call(make("feedback", good_feedback())).ok);

    cap.release("client-1", "");

    REQUIRE(table.triggers().size() == 1);
    REQUIRE(table.feedback().size() == 1);
}

TEST_CASE("disabling a plugin takes its declarations and nobody else's") {
    DeclarationTable table;
    DeclareCapability cap(&table, immediate());
    REQUIRE(cap.call(make("trigger", good_trigger(), "plug-a")).ok);
    REQUIRE(cap.call(make("trigger", good_trigger(), "plug-b")).ok);

    cap.release("", "plug-a");

    REQUIRE(table.triggers().size() == 1);
    REQUIRE(table.triggers()[0].plugin == "plug-b");
}

TEST_CASE("validation happens before the post, not inside it") {
    // The real post hops to the engine thread, so the answer the panel gets is
    // decided here. A bad body must be refused on the spot and a good one
    // accepted on the spot; only the mutation is allowed to be late.
    DeclarationTable table;
    std::vector<std::function<void()>> deferred;
    DeclareCapability cap(&table, [&](std::function<void()> job) {
        deferred.push_back(std::move(job));   // never run
    });

    nlohmann::json bad = good_trigger();
    bad["source"]["kind"] = "note";
    REQUIRE_FALSE(cap.call(make("trigger", bad)).ok);
    REQUIRE(deferred.empty());

    REQUIRE(cap.call(make("trigger", good_trigger())).ok);
    REQUIRE(deferred.size() == 1);
    REQUIRE(table.triggers().empty());   // still queued

    deferred[0]();
    REQUIRE(table.triggers().size() == 1);
}

TEST_CASE("the cap is charged at validation, so a burst cannot outrun the queue") {
    // With the mutation deferred, count_for still reads zero, so a plugin firing
    // its whole budget in one turn would be waved through and the table would
    // blow past the cap when the queue drained.
    DeclarationTable table;
    std::vector<std::function<void()>> deferred;
    DeclareCapability cap(&table, [&](std::function<void()> job) {
        deferred.push_back(std::move(job));
    });

    for (std::size_t i = 0; i < kMaxDeclarationsPerPlugin; ++i)
        REQUIRE(cap.call(make("trigger", good_trigger("id" + std::to_string(i)))).ok);

    REQUIRE_FALSE(cap.call(make("trigger", good_trigger("over"))).ok);

    for (auto& job : deferred) job();
    REQUIRE(table.triggers().size() == kMaxDeclarationsPerPlugin);
}

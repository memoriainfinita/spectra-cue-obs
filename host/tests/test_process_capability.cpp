// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/process_capability.h>

#include "fake_child_process.h"

using namespace spectra::host;

namespace {
CapabilityCall proc_call(const std::string& method, nlohmann::json args,
                         const std::string& ref = "p#1", const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "process";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("spawn starts the program with its arguments and answers on the ref") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    ProcessCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    auto r = cap.call(proc_call(
        "spawn", {{"program", "ffmpeg"}, {"args", {"-version"}}, {"cwd", "C:/tmp"}}));
    REQUIRE(r.ok);
    REQUIRE(st.launches.size() == 1);
    REQUIRE(st.launches[0].program == "ffmpeg");
    REQUIRE(st.launches[0].args == std::vector<std::string>{"-version"});
    REQUIRE(st.launches[0].cwd == "C:/tmp");
    REQUIRE(pushed.empty());   // nothing has run yet
}

TEST_CASE("the four things a child does arrive as named events") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    ProcessCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}})).ok);

    ProcessEvent started;
    started.kind = ProcessEvent::Kind::started;
    started.pid = 4242;
    st.fire(0, started);

    ProcessEvent out;
    out.kind = ProcessEvent::Kind::stdout_data;
    out.data = {104, 105};
    st.fire(0, out);

    ProcessEvent err;
    err.kind = ProcessEvent::Kind::stderr_data;
    err.data = {33};
    st.fire(0, err);

    ProcessEvent done;
    done.kind = ProcessEvent::Kind::exited;
    done.code = 3;
    st.fire(0, done);

    REQUIRE(pushed.size() == 4);
    REQUIRE(pushed[0]["payload"]["event"] == "started");
    REQUIRE(pushed[0]["payload"]["pid"] == 4242);
    REQUIRE(pushed[1]["payload"]["event"] == "stdout");
    // Bytes, not a string: a child's output has whatever encoding it feels like
    // and decoding it here would be guessing on the plugin's behalf.
    REQUIRE(pushed[1]["payload"]["data"] == nlohmann::json::array({104, 105}));
    REQUIRE(pushed[2]["payload"]["event"] == "stderr");
    REQUIRE(pushed[3]["payload"]["event"] == "exited");
    REQUIRE(pushed[3]["payload"]["code"] == 3);
}

TEST_CASE("write feeds the child standard input and kill ends it") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}})).ok);

    REQUIRE(cap.call(proc_call("write", {{"ref", "p#1"}, {"data", {113}}}, "")).ok);
    REQUIRE(st.writes.size() == 1);
    REQUIRE(st.writes[0] == std::vector<unsigned char>{113});

    REQUIRE(cap.call(proc_call("kill", {{"ref", "p#1"}}, "")).ok);
    REQUIRE(st.kills == 1);
}

TEST_CASE("killing a ref that was never spawned says not_found") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(proc_call("kill", {{"ref", "p#9"}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("a panel leaving kills the children it started") {
    // The decision, written down: a process is treated like every other resource
    // this pair owns. Anything that has to outlive the panel is declared, not
    // spawned.
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    REQUIRE(st.kills == 1);
}

TEST_CASE("disabling a plugin kills its children in every panel") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli2")).ok);

    cap.release("", "p");
    REQUIRE(st.kills == 2);
}

TEST_CASE("an event from a child whose owner already left is not delivered") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    int pushes = 0;
    ProcessCapability cap(&factory,
                          [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    ProcessEvent done;
    done.kind = ProcessEvent::Kind::exited;
    st.fire(0, done);
    REQUIRE(pushes == 0);
}

TEST_CASE("process refuses bad arguments and unknown methods") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(proc_call("spawn", nlohmann::json::object())).error ==
            std::string(kErrBadArgs));                                       // no program
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}, {"args", "a b"}})).error ==
            std::string(kErrBadArgs));                                       // args must be a list
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}, {"args", {1}}})).error ==
            std::string(kErrBadArgs));                                       // of strings
    auto no_ref = proc_call("spawn", {{"program", "x"}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(proc_call("signal", {{"ref", "p#1"}}, "")).error ==
            std::string(kErrUnknownMethod));
}

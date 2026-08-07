// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/capability_registry.h>

using namespace spectra::host;

namespace {
struct RecordingCapability : Capability {
    std::vector<CapabilityCall> calls;
    std::vector<std::pair<std::string, std::string>> released;
    std::vector<std::string> closed;

    CapabilityResult call(const CapabilityCall& c) override {
        calls.push_back(c);
        if (c.method != "ping") return CapabilityResult::bad(kErrUnknownMethod);
        return CapabilityResult::good(nlohmann::json{{"echo", c.args.value("v", 0)}});
    }
    void release(const std::string& client, const std::string& plugin) override {
        released.push_back({client, plugin});
    }
    void close_ref(const std::string&, const std::string&, const std::string& ref) override {
        closed.push_back(ref);
    }
};

CapabilityCall make_call(std::string cap, std::string method) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = std::move(cap);
    c.method = std::move(method);
    return c;
}
}  // namespace

TEST_CASE("dispatch reaches the named capability and carries its args back") {
    CapabilityRegistry reg;
    auto owned = std::make_unique<RecordingCapability>();
    auto* rec = owned.get();
    reg.add("demo", std::move(owned));

    REQUIRE(reg.has("demo"));
    auto c = make_call("demo", "ping");
    c.args = {{"v", 7}};
    CapabilityResult r = reg.dispatch(c);
    REQUIRE(r.ok);
    REQUIRE(r.result["echo"] == 7);
    REQUIRE(rec->calls.size() == 1);
    REQUIRE(rec->calls[0].client == "cli1");
}

TEST_CASE("an unknown capability or method is named and not swallowed") {
    CapabilityRegistry reg;
    reg.add("demo", std::make_unique<RecordingCapability>());

    CapabilityResult unknown = reg.dispatch(make_call("nope", "ping"));
    REQUIRE_FALSE(unknown.ok);
    REQUIRE(unknown.error == std::string(kErrUnknownCapability));

    CapabilityResult method = reg.dispatch(make_call("demo", "wat"));
    REQUIRE_FALSE(method.ok);
    REQUIRE(method.error == std::string(kErrUnknownMethod));
}

TEST_CASE("a call with no owner is refused before it reaches the capability") {
    CapabilityRegistry reg;
    auto owned = std::make_unique<RecordingCapability>();
    auto* rec = owned.get();
    reg.add("demo", std::move(owned));

    auto no_client = make_call("demo", "ping");
    no_client.client = "";
    REQUIRE(reg.dispatch(no_client).error == std::string(kErrBadCall));

    auto no_plugin = make_call("demo", "ping");
    no_plugin.plugin = "";
    REQUIRE(reg.dispatch(no_plugin).error == std::string(kErrBadCall));

    auto bad_plugin = make_call("demo", "ping");
    bad_plugin.plugin = "../escape";
    REQUIRE(reg.dispatch(bad_plugin).error == std::string(kErrBadCall));

    // An untaggable resource can never be closed: none of these may run.
    REQUIRE(rec->calls.empty());
}

TEST_CASE("close is a registry verb translated to the owner triple") {
    CapabilityRegistry reg;
    auto owned = std::make_unique<RecordingCapability>();
    auto* rec = owned.get();
    reg.add("demo", std::move(owned));

    auto c = make_call("demo", "close");
    c.ref = "probe-plugin#3";
    REQUIRE(reg.dispatch(c).ok);
    REQUIRE(rec->closed.size() == 1);
    REQUIRE(rec->closed[0] == "probe-plugin#3");
    REQUIRE(rec->calls.empty());   // never seen by the capability's own dispatch

    auto no_ref = make_call("demo", "close");
    REQUIRE(reg.dispatch(no_ref).error == std::string(kErrBadArgs));
}

TEST_CASE("release fans out to every capability with wildcards") {
    CapabilityRegistry reg;
    auto a = std::make_unique<RecordingCapability>();
    auto b = std::make_unique<RecordingCapability>();
    auto* ra = a.get();
    auto* rb = b.get();
    reg.add("one", std::move(a));
    reg.add("two", std::move(b));

    reg.release("cli1", "");            // a panel went away
    reg.release("", "probe-plugin");    // a plugin was disabled machine-wide

    REQUIRE(ra->released.size() == 2);
    REQUIRE(rb->released.size() == 2);
    REQUIRE(ra->released[0] == std::make_pair(std::string("cli1"), std::string("")));
    REQUIRE(ra->released[1] == std::make_pair(std::string(""), std::string("probe-plugin")));
    REQUIRE(reg.names() == std::vector<std::string>{"one", "two"});
}

TEST_CASE("the shared error vocabulary is one set of spellings and not per capability") {
    // Four capabilities could each invent "busy"/"BUSY"/"in_use". A plugin
    // switching on the string needs one spelling, decided once.
    REQUIRE(std::string(kErrBusy) == "busy");
    REQUIRE(std::string(kErrNotFound) == "not_found");
    REQUIRE(std::string(kErrDenied) == "denied");
    REQUIRE(std::string(kErrTimeout) == "timeout");
    REQUIRE(std::string(kErrTooLarge) == "too_large");
    REQUIRE(std::string(kErrClosed) == "closed");
}

TEST_CASE("bytes cross as integers and anything outside a byte is refused") {
    // Masking 300 down to 44 would put a wrong byte on a wire the plugin
    // believes it controls; naming it is the only honest answer.
    std::vector<unsigned char> out;
    REQUIRE(bytes_from_json(nlohmann::json::array({0, 65, 255}), out));
    REQUIRE(out == std::vector<unsigned char>{0, 65, 255});

    REQUIRE_FALSE(bytes_from_json(nlohmann::json::array({256}), out));
    REQUIRE_FALSE(bytes_from_json(nlohmann::json::array({-1}), out));
    REQUIRE_FALSE(bytes_from_json(nlohmann::json::array({"a"}), out));
    REQUIRE_FALSE(bytes_from_json(nlohmann::json("not an array"), out));

    const unsigned char raw[] = {1, 2, 250};
    REQUIRE(bytes_to_json(raw, 3) == nlohmann::json::array({1, 2, 250}));
    REQUIRE(bytes_to_json(raw, 0) == nlohmann::json::array());
}

// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/http_capability.h>

#include "fake_http_sender.h"

using namespace spectra::host;

namespace {
CapabilityCall http_call(nlohmann::json args) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "http";
    c.method = "request";
    c.ref = "probe-plugin#1";
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("http request goes to any url and the reply comes back on the ref") {
    FakeHttpSender sender;
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    HttpCapability cap(&sender, [&pushed](const std::string& client, const nlohmann::json& p) {
        pushed.push_back({client, p});
    });

    CapabilityResult r = cap.call(http_call({{"url", "http://127.0.0.1:9999/hook"},
                                             {"method", "POST"},
                                             {"headers", {{"X-Tag", "spectra"}}},
                                             {"body", "hello"}}));
    REQUIRE(r.ok);
    REQUIRE(pushed.empty());   // nothing is known yet: the answer is async

    REQUIRE(sender.raw.size() == 1);
    REQUIRE(sender.raw[0].req.url == "http://127.0.0.1:9999/hook");
    REQUIRE(sender.raw[0].req.method == "POST");
    REQUIRE(sender.raw[0].req.body == "hello");
    REQUIRE(sender.raw[0].req.headers.size() == 1);
    REQUIRE(sender.raw[0].req.headers[0].name == "X-Tag");

    sender.complete(0, HttpReply{200, "{\"ok\":1}", ""});
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["type"] == "plugin_event");
    REQUIRE(pushed[0].second["ref"] == "probe-plugin#1");
    REQUIRE(pushed[0].second["capability"] == "http");
    REQUIRE(pushed[0].second["payload"]["status"] == 200);
    REQUIRE(pushed[0].second["payload"]["body"] == "{\"ok\":1}");
    REQUIRE(pushed[0].second["payload"]["error"] == "");
}

TEST_CASE("a non-2xx status is an answer for a plugin, not an error") {
    // The cue path treats it as a failure (real_http_sender), because a cue has
    // nobody to hand a 404 to. A plugin does: it reads the status.
    FakeHttpSender sender;
    std::vector<nlohmann::json> pushed;
    HttpCapability cap(&sender, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    REQUIRE(cap.call(http_call({{"url", "http://x/missing"}})).ok);
    sender.complete(0, HttpReply{404, "nope", ""});
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0]["payload"]["status"] == 404);
    REQUIRE(pushed[0]["payload"]["body"] == "nope");
    REQUIRE(pushed[0]["payload"]["error"] == "");
}

TEST_CASE("a failed http request reaches the plugin as an event and not as silence") {
    FakeHttpSender sender;
    std::vector<nlohmann::json> pushed;
    HttpCapability cap(&sender, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    REQUIRE(cap.call(http_call({{"url", "http://127.0.0.1:1/nope"}})).ok);
    sender.complete(0, HttpReply{0, "", "Connection refused"});
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0]["payload"]["status"] == 0);
    REQUIRE(pushed[0]["payload"]["error"] == "Connection refused");
}

TEST_CASE("http refuses a request with no url, no ref or a bad header map") {
    FakeHttpSender sender;
    HttpCapability cap(&sender, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(http_call({{"method", "GET"}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(http_call({{"url", ""}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(http_call({{"url", "http://x/"}, {"headers", "X-Tag: 1"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(http_call({{"url", "http://x/"}, {"headers", {{"X-Tag", 1}}}})).error ==
            std::string(kErrBadArgs));

    auto no_ref = http_call({{"url", "http://x/"}});
    no_ref.ref = "";
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));   // the reply would have nowhere to go

    auto unknown = http_call({{"url", "http://x/"}});
    unknown.method = "download";
    REQUIRE(cap.call(unknown).error == std::string(kErrUnknownMethod));
    REQUIRE(sender.raw.empty());
}

TEST_CASE("a reply for a panel that already left is dropped and not pushed") {
    FakeHttpSender sender;
    int pushes = 0;
    HttpCapability cap(&sender, [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });

    REQUIRE(cap.call(http_call({{"url", "http://x/"}})).ok);
    cap.release("cli1", "");            // the panel closed while the request was in flight
    sender.complete(0, HttpReply{200, "late", ""});
    REQUIRE(pushes == 0);
}

TEST_CASE("a reply is delivered once, and a second completion finds nothing") {
    FakeHttpSender sender;
    int pushes = 0;
    HttpCapability cap(&sender, [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });

    REQUIRE(cap.call(http_call({{"url", "http://x/"}})).ok);
    sender.complete(0, HttpReply{200, "a", ""});
    sender.complete(0, HttpReply{200, "a", ""});
    REQUIRE(pushes == 1);
}

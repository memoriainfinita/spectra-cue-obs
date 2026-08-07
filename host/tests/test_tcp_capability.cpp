// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/tcp_capability.h>

#include "fake_tcp_connection.h"

using namespace spectra::host;

namespace {
CapabilityCall tcp_call(const std::string& method, nlohmann::json args,
                        const std::string& ref = "p#1", const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "tcp";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("tcp connect returns a handle at once instead of waiting on the handshake") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    TcpCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    auto r = cap.call(tcp_call("connect", {{"host", "127.0.0.1"}, {"port", 7000}}));
    REQUIRE(r.ok);
    REQUIRE(st.attempts.size() == 1);
    REQUIRE(st.attempts[0].host == "127.0.0.1");
    REQUIRE(st.attempts[0].port == 7000);
    REQUIRE(pushed.empty());   // nothing has happened on the wire yet
}

TEST_CASE("the three things a socket does all arrive on the ref that opened it") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    TcpCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}})).ok);

    st.fire(0, TcpEvent{TcpEvent::Kind::connected, {}, ""});
    st.fire(0, TcpEvent{TcpEvent::Kind::data, {65, 66}, ""});
    st.fire(0, TcpEvent{TcpEvent::Kind::closed, {}, "Connection reset"});

    REQUIRE(pushed.size() == 3);
    REQUIRE(pushed[0]["ref"] == "p#1");
    REQUIRE(pushed[0]["capability"] == "tcp");
    REQUIRE(pushed[0]["payload"]["event"] == "connected");
    REQUIRE(pushed[1]["payload"]["event"] == "data");
    REQUIRE(pushed[1]["payload"]["data"] == nlohmann::json::array({65, 66}));
    REQUIRE(pushed[2]["payload"]["event"] == "closed");
    REQUIRE(pushed[2]["payload"]["error"] == "Connection reset");
}

TEST_CASE("tcp write is synchronous because handing bytes to a socket is bounded") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}})).ok);

    REQUIRE(cap.call(tcp_call("write", {{"ref", "p#1"}, {"data", {1, 2, 3}}}, "")).ok);
    REQUIRE(st.writes.size() == 1);
    REQUIRE(st.writes[0] == std::vector<unsigned char>{1, 2, 3});
}

TEST_CASE("writing to a ref that was never opened says not_found") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(tcp_call("write", {{"ref", "p#9"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("writing to a socket the other end dropped says closed and not denied") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}})).ok);
    st.write_fails = true;

    auto r = cap.call(tcp_call("write", {{"ref", "p#1"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrClosed));
}

TEST_CASE("a panel leaving drops its connections and stops their events") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    int pushes = 0;
    TcpCapability cap(&factory, [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    st.fire(0, TcpEvent{TcpEvent::Kind::data, {1}, ""});
    REQUIRE(pushes == 0);
}

TEST_CASE("closing one connection leaves the other panel connection alive") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    std::vector<std::string> clients;
    TcpCapability cap(&factory, [&clients](const std::string& c, const nlohmann::json&) {
        clients.push_back(c);
    });
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 2}}, "p#1", "cli2")).ok);

    cap.close_ref("cli1", "p", "p#1");
    st.fire(0, TcpEvent{TcpEvent::Kind::data, {1}, ""});
    st.fire(1, TcpEvent{TcpEvent::Kind::data, {2}, ""});
    REQUIRE(clients == std::vector<std::string>{"cli2"});
}

TEST_CASE("tcp refuses bad arguments and unknown methods") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(tcp_call("connect", {{"port", 1}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 0}})).error ==
            std::string(kErrBadArgs));
    auto no_ref = tcp_call("connect", {{"host", "h"}, {"port", 1}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(tcp_call("listen", {{"port", 1}})).error == std::string(kErrUnknownMethod));
}

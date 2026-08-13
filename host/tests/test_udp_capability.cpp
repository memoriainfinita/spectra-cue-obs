// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/udp_capability.h>

#include "fake_udp_socket.h"

using namespace spectra::host;

namespace {
CapabilityCall udp_call(const std::string& method, nlohmann::json args,
                        const std::string& ref = "p#1", const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "udp";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("udp send puts the bytes on the wire without opening a named resource") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    auto r = cap.call(
        udp_call("send", {{"host", "10.0.0.5"}, {"port", 6454}, {"data", {0, 1, 255}}}, ""));
    REQUIRE(r.ok);
    REQUIRE(st.sent.size() == 1);
    REQUIRE(st.sent[0].host == "10.0.0.5");
    REQUIRE(st.sent[0].port == 6454);
    REQUIRE(st.sent[0].data == std::vector<unsigned char>{0, 1, 255});
}

TEST_CASE("udp send asks for broadcast explicitly and names the interface") {
    // A machine with a lighting NIC has more than one route; leaving it to the OS
    // sends the show's Art-Net out of whichever it liked.
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("send", {{"host", "255.255.255.255"},
                                       {"port", 6454},
                                       {"data", {1}},
                                       {"broadcast", true},
                                       {"iface", "192.168.20.4"}}, "")).ok);
    REQUIRE(st.broadcast);
    REQUIRE(st.ifaces.size() == 1);
    REQUIRE(st.ifaces[0] == "192.168.20.4");
}

TEST_CASE("a send socket reuses one socket per interface rather than one per datagram") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    for (int i = 0; i < 5; ++i)
        REQUIRE(cap.call(udp_call("send", {{"host", "h"}, {"port", 1}, {"data", {1}}}, "")).ok);
    REQUIRE(factory.created == 1);
}

TEST_CASE("udp listen binds and hands each datagram to the ref that opened it") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    UdpCapability cap(&factory, [&pushed](const std::string& c, const nlohmann::json& p) {
        pushed.push_back({c, p});
    });

    auto r = cap.call(udp_call("listen", {{"port", 5568}}));
    REQUIRE(r.ok);
    REQUIRE(r.result["port"] == 5568);
    REQUIRE(st.bound_ports == std::vector<int>{5568});
    REQUIRE(st.receiver);

    st.receiver(UdpEndpoint{"10.0.0.9", 1234}, std::vector<unsigned char>{7, 8});
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["ref"] == "p#1");
    REQUIRE(pushed[0].second["capability"] == "udp");
    REQUIRE(pushed[0].second["payload"]["host"] == "10.0.0.9");
    REQUIRE(pushed[0].second["payload"]["port"] == 1234);
    REQUIRE(pushed[0].second["payload"]["data"] == nlohmann::json::array({7, 8}));
}

TEST_CASE("a second listener on a port the host already gave out is told busy") {
    // A bound unicast UDP port has exactly one owner in the OS. Two panels
    // running the same plugin both ask; the model allows two owners and the
    // system does not.
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli1")).ok);
    auto r = cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli2"));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrBusy));
}

TEST_CASE("two listeners on one multicast port are allowed because that is how sACN is received") {
    // The exclusivity rule must not refuse the case multicast was added for.
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}, {"group", "239.255.0.1"}},
                              "p#1", "cli1")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}, {"group", "239.255.0.2"}},
                              "p#1", "cli2")).ok);
    // A unicast bind on that same port is still exclusive among unicast binds.
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#2", "cli3")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#3", "cli3")).error ==
            std::string(kErrBusy));
}

TEST_CASE("a bind the operating system refuses is reported as busy and not as ok") {
    FakeUdpState st;
    st.bind_error = "address in use";
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    auto r = cap.call(udp_call("listen", {{"port", 5568}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrBusy));
}

TEST_CASE("udp joins a multicast group on the socket the ref names") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}})).ok);
    REQUIRE(cap.call(udp_call("join", {{"ref", "p#1"}, {"group", "239.255.0.1"}}, "")).ok);
    REQUIRE(st.joined == std::vector<std::string>{"239.255.0.1"});
    REQUIRE(cap.call(udp_call("leave", {{"ref", "p#1"}, {"group", "239.255.0.1"}}, "")).ok);
    REQUIRE(st.joined.empty());
}

TEST_CASE("joining a group on a ref that was never opened says not_found") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(udp_call("join", {{"ref", "p#7"}, {"group", "239.255.0.1"}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("closing a listener frees the port for the next asker") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli1")).ok);
    cap.close_ref("cli1", "p", "p#1");
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli2")).ok);
}

TEST_CASE("a panel leaving closes its listeners and leaves another panel alone") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5569}}, "p#1", "cli2")).ok);
    cap.release("cli1", "");
    // cli1's port is free again; cli2's is still taken.
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#2", "cli3")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5569}}, "p#2", "cli3")).error ==
            std::string(kErrBusy));
}

TEST_CASE("udp refuses bad arguments and unknown methods") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("send", {{"port", 1}, {"data", {1}}}, "")).error ==
            std::string(kErrBadArgs));                                    // no host
    REQUIRE(cap.call(udp_call("send", {{"host", "h"}, {"data", {1}}}, "")).error ==
            std::string(kErrBadArgs));                                    // no port
    REQUIRE(cap.call(udp_call("send", {{"host", "h"}, {"port", 70000}, {"data", {1}}}, "")).error ==
            std::string(kErrBadArgs));                                    // port out of range
    REQUIRE(cap.call(udp_call("send", {{"host", "h"}, {"port", 1}, {"data", {300}}}, "")).error ==
            std::string(kErrBadArgs));                                    // not a byte
    auto no_ref = udp_call("listen", {{"port", 5568}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));          // nowhere to deliver
    REQUIRE(cap.call(udp_call("broadcast", {{"host", "h"}}, "")).error ==
            std::string(kErrUnknownMethod));
}

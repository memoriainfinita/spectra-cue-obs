// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/lan_addresses.h>

using namespace spectra::host;

TEST_CASE("usable_ipv4 keeps up, non-loopback, non-link-local IPv4 in order") {
    std::vector<NicAddr> nics{
        {"127.0.0.1", true, true, true},     // loopback -> out
        {"192.168.1.50", true, false, true}, // in
        {"10.0.0.9", true, false, false},    // down -> out
        {"fe80::1", false, false, true},     // ipv6 -> out
        {"169.254.83.107", true, false, true}, // link-local APIPA -> out
        {"192.168.1.51", true, false, true}, // in
    };
    auto out = usable_ipv4(nics);
    REQUIRE(out == std::vector<std::string>{"192.168.1.50", "192.168.1.51"});
}

TEST_CASE("usable_ipv4 handles no candidates") {
    std::vector<NicAddr> nics{{"127.0.0.1", true, true, true}};
    REQUIRE(usable_ipv4(nics).empty());
}

TEST_CASE("order_by_preferred puts the routable address first and keeps the rest") {
    // The order this machine reports them in (s93): Tailscale first, the actual
    // LAN address third. Picking by position is the trap this exists to avoid.
    std::vector<std::string> hosts{"100.92.207.56", "192.168.56.1", "192.168.1.34",
                                   "172.20.176.1"};
    auto out = order_by_preferred(hosts, "192.168.1.34");
    REQUIRE(out.size() == 4);
    REQUIRE(out[0] == "192.168.1.34");
    REQUIRE(out[1] == "100.92.207.56");
    REQUIRE(out[2] == "192.168.56.1");
    REQUIRE(out[3] == "172.20.176.1");
}

TEST_CASE("order_by_preferred leaves the list alone when the guess is not in it") {
    std::vector<std::string> hosts{"192.168.1.34", "10.0.0.9"};
    REQUIRE(order_by_preferred(hosts, "192.168.99.99") == hosts);
    REQUIRE(order_by_preferred(hosts, "") == hosts);
    REQUIRE(order_by_preferred({}, "192.168.1.34").empty());
}

TEST_CASE("make_lan_urls builds one url per host") {
    auto urls = make_lan_urls({"192.168.1.50", "10.0.0.9"}, 4470);
    REQUIRE(urls == std::vector<std::string>{
        "http://192.168.1.50:4470/", "http://10.0.0.9:4470/"});
    REQUIRE(make_lan_urls({}, 4470).empty());
}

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

TEST_CASE("make_lan_urls builds one url per host") {
    auto urls = make_lan_urls({"192.168.1.50", "10.0.0.9"}, 4470);
    REQUIRE(urls == std::vector<std::string>{
        "http://192.168.1.50:4470/", "http://10.0.0.9:4470/"});
    REQUIRE(make_lan_urls({}, 4470).empty());
}

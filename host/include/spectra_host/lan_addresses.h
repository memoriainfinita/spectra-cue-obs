// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

namespace spectra::host {

struct NicAddr {
    std::string ip;
    bool is_ipv4{false};
    bool is_loopback{false};
    bool is_up{false};
};

// Pure: the IPv4, non-loopback, up addresses, in input order.
std::vector<std::string> usable_ipv4(const std::vector<NicAddr>& nics);

// Pure: the same addresses with `preferred` moved to the front, if it is one of
// them. The machine that runs OBS commonly has four (LAN, VPN, VirtualBox, WSL)
// and only
// one of them is the address another device on the network can reach; the
// caller finds it by asking the OS which interface a route out would use. None
// is ever dropped: the list is also the Host allowlist, and the guess can miss.
std::vector<std::string> order_by_preferred(const std::vector<std::string>& hosts,
                                            const std::string& preferred);

// Pure: "http://<host>:<port>/" for each host.
std::vector<std::string> make_lan_urls(const std::vector<std::string>& hosts, int port);

}  // namespace spectra::host

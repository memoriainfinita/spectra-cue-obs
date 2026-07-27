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

// Pure: "http://<host>:<port>/" for each host.
std::vector<std::string> make_lan_urls(const std::vector<std::string>& hosts, int port);

}  // namespace spectra::host

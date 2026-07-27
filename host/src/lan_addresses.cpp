// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/lan_addresses.h>

namespace spectra::host {

std::vector<std::string> usable_ipv4(const std::vector<NicAddr>& nics) {
    std::vector<std::string> out;
    for (const auto& n : nics)
        if (n.is_ipv4 && !n.is_loopback && n.is_up) out.push_back(n.ip);
    return out;
}

std::vector<std::string> make_lan_urls(const std::vector<std::string>& hosts, int port) {
    std::vector<std::string> out;
    out.reserve(hosts.size());
    for (const auto& h : hosts)
        out.push_back("http://" + h + ":" + std::to_string(port) + "/");
    return out;
}

}  // namespace spectra::host

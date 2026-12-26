// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <nlohmann/json.hpp>
#include <spectra_host/osc_sender.h>

namespace spectra::host {

struct FakeOscSender : OscSender {
    std::map<std::string, spectra::OscDestination> map;
    std::vector<nlohmann::json> sent;   // one entry per send() call

    void set_destinations(const std::vector<spectra::OscDestination>& dests) override {
        map.clear();
        for (const auto& d : dests) map[d.id] = d;
    }
    std::string fail;   // what send() answers for a known destination
    std::string send(const std::string& dest_id, const std::vector<std::byte>& datagram) override {
        auto it = map.find(dest_id);
        nlohmann::json bytes = nlohmann::json::array();
        for (std::byte b : datagram) bytes.push_back(static_cast<int>(static_cast<unsigned char>(b)));
        sent.push_back({{"dest", dest_id},
                        {"host", it == map.end() ? "" : it->second.host},
                        {"port", it == map.end() ? 0 : it->second.port},
                        {"bytes", bytes}});
        return it == map.end() ? "unknown destination '" + dest_id + "'" : fail;
    }
};

}  // namespace spectra::host

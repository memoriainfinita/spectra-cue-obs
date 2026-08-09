// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <set>
#include <nlohmann/json.hpp>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

struct FakeMidiSender : MidiSender {
    std::map<std::string, spectra::MidiDestination> map;
    std::vector<nlohmann::json> sent;

    void set_destinations(const std::vector<spectra::MidiDestination>& dests) override {
        map.clear();
        for (const auto& d : dests) map[d.id] = d;
    }
    std::vector<nlohmann::json> raw;
    // Ports the machine does not have. The real sender answers false for these
    // and writes nothing, which is the case nobody could see before.
    std::set<std::string> absent_ports;

    bool send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) override {
        if (absent_ports.count(port_name)) return false;
        nlohmann::json jb = nlohmann::json::array();
        for (std::byte b : bytes) jb.push_back(static_cast<int>(static_cast<unsigned char>(b)));
        raw.push_back({{"port", port_name}, {"bytes", jb}});
        return true;
    }
    bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) override {
        nlohmann::json jb = nlohmann::json::array();
        for (std::byte b : bytes) jb.push_back(static_cast<int>(static_cast<unsigned char>(b)));
        auto it = map.find(dest_id);
        sent.push_back({{"dest", dest_id},
                        {"port", it == map.end() ? "" : it->second.port_name},
                        {"bytes", jb}});
        return it != map.end();
    }
};

}  // namespace spectra::host

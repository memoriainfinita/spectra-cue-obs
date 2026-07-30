// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <string>
#include <vector>

#include <spectra_host/http_sender.h>

namespace spectra::host {

struct FakeHttpSender : HttpSender {
    std::map<std::string, spectra::HttpDestination> map;
    struct Sent { std::string cue_id; http_request::ResolvedRequest req; };
    std::vector<Sent> sent;

    void set_destinations(const std::vector<spectra::HttpDestination>& dests) override {
        map.clear();
        for (const auto& d : dests) map[d.id] = d;
    }
    bool send(const std::string& dest_id, const http_request::HttpCall& call,
              const std::string& cue_id) override {
        auto it = map.find(dest_id);
        if (it == map.end()) return false;
        sent.push_back({cue_id, http_request::resolve(it->second, call)});
        return true;
    }
};

}  // namespace spectra::host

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
    struct Raw { http_request::ResolvedRequest req; HttpDone done; };
    std::vector<Raw> raw;

    void send_raw(const http_request::ResolvedRequest& req, HttpDone done) override {
        raw.push_back({req, std::move(done)});
    }
    // Tests decide when a request answers: the point of the capability is that
    // the reply arrives later, and a fake that answered inline would never show
    // an ordering bug.
    void complete(std::size_t i, const HttpReply& reply) {
        if (i < raw.size() && raw[i].done) raw[i].done(reply);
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

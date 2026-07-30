// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

#include <spectra/show.h>                     // HttpDestination
#include <spectra_host/http_request.h>        // HttpCall

namespace spectra::host {

// The only network-touching seam for HTTP output. Owns the live destination map
// (synced from the show). The real impl fires via QNetworkAccessManager on the
// GUI thread; the fake records calls. send() carries the originating cue_id so an
// ASYNC failure can be attributed to its cue after the cue instance is gone.
class HttpSender {
public:
    virtual ~HttpSender() = default;
    virtual void set_destinations(const std::vector<spectra::HttpDestination>& dests) = 0;
    // false if dest_id is unknown (sync). HTTP success/failure is async, not here.
    virtual bool send(const std::string& dest_id,
                      const http_request::HttpCall& call,
                      const std::string& cue_id) = 0;
};

}  // namespace spectra::host

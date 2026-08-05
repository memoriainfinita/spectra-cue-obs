// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <string>
#include <vector>

#include <spectra/show.h>                     // HttpDestination
#include <spectra_host/http_request.h>        // HttpCall

namespace spectra::host {

// What came back. status 0 with a non-empty error means the request never got
// an HTTP answer at all (DNS, refused, timeout). A non-2xx status is NOT an
// error here: the cue path decides that a 404 is a failure because a cue has
// nobody to hand it to; a plugin reads the status itself.
struct HttpReply {
    int status{0};
    std::string body;
    std::string error;
};
using HttpDone = std::function<void(const HttpReply&)>;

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
    // A fully formed request with no show destination in between, answered on
    // the callback. The cue path cannot use this: it has no reply to deliver and
    // its errors are attributed to a cue id. done runs on the GUI thread.
    virtual void send_raw(const http_request::ResolvedRequest& req, HttpDone done) = 0;
};

}  // namespace spectra::host

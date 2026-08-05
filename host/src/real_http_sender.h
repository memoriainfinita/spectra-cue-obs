// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: may include Qt directly (never in the test target).
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <QNetworkAccessManager>

#include <spectra_host/http_sender.h>

namespace spectra::host {

// Fires HTTP requests via QNetworkAccessManager. QNAM is async and needs an event
// loop, so it lives on the GUI thread (unlike RealOscSender's stack UDP socket).
// send() runs on the engine thread and marshals the resolved request to the GUI
// thread (invokeMethod with qnam_ as context). Async failures call error_sink_.
class RealHttpSender : public HttpSender {
public:
    // error_sink is called (on the GUI thread) with (cue_id, message) on failure.
    explicit RealHttpSender(std::function<void(const std::string&, const std::string&)> error_sink);
    ~RealHttpSender() override;

    void set_destinations(const std::vector<spectra::HttpDestination>& dests) override;
    bool send(const std::string& dest_id, const http_request::HttpCall& call,
              const std::string& cue_id) override;
    void send_raw(const http_request::ResolvedRequest& req, HttpDone done) override;

private:
    void fire(const http_request::ResolvedRequest& req, HttpDone done);   // GUI thread

    std::map<std::string, spectra::HttpDestination> map_;   // engine thread only
    QNetworkAccessManager* qnam_;                           // GUI thread
    std::function<void(const std::string&, const std::string&)> error_sink_;
};

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

#include <spectra/show.h>   // HttpHeader, HttpDestination

namespace spectra::host::http_request {

// The per-cue half of an HTTP request (opaque cue params, decoded).
struct HttpCall {
    std::string method;
    std::string path;
    std::vector<spectra::HttpHeader> headers;
    std::string body;
};

// A fully resolved request, ready to fire. Pure result of dest + call.
struct ResolvedRequest {
    std::string url;
    std::string method;
    std::vector<spectra::HttpHeader> headers;
    std::string body;
};

// Join base_url + path (exactly one slash), merge default headers with the
// cue's (cue wins, case-insensitive by name), pass method/body through.
ResolvedRequest resolve(const spectra::HttpDestination& dest, const HttpCall& call);

}  // namespace spectra::host::http_request

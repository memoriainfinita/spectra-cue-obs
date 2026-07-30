// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/http_request.h>

#include <algorithm>
#include <cctype>

namespace spectra::host::http_request {

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

ResolvedRequest resolve(const spectra::HttpDestination& dest, const HttpCall& call) {
    ResolvedRequest r;

    std::string base = dest.base_url;
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (call.path.empty()) {
        r.url = base;
    } else {
        std::string path = call.path;
        if (path.front() != '/') path = "/" + path;
        r.url = base + path;
    }

    r.headers = dest.headers;
    for (const auto& h : call.headers) {
        auto it = std::find_if(r.headers.begin(), r.headers.end(),
            [&](const spectra::HttpHeader& e) { return lower(e.name) == lower(h.name); });
        if (it != r.headers.end())
            it->value = h.value;         // override the default's value, keep its name
        else
            r.headers.push_back(h);
    }

    r.method = call.method;
    r.body = call.body;
    return r;
}

}  // namespace spectra::host::http_request

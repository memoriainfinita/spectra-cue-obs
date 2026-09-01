// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <string_view>

namespace spectra::host {

struct HttpRequest {
    std::string method;
    std::string path;                              // without the query string
    std::map<std::string, std::string> query;      // percent-decoded values
    std::map<std::string, std::string> headers;    // lowercased keys
    std::string body;
};

// Incremental per-socket buffer: feed() chunks as they arrive; ready when the
// full head + Content-Length body is in. One request per connection (the
// bridge answers and closes; keep-alive is not needed locally).
class HttpRequestBuffer {
public:
    static constexpr std::size_t kMaxRequestBytes = 1 << 20;  // spec: body size limit
    enum class Status { need_more, ready, too_large, bad };
    Status feed(std::string_view chunk);
    HttpRequest take();  // valid once feed returned ready; resets the buffer

private:
    std::string data_;
    HttpRequest parsed_;
    bool ready_{false};
};

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_http.h>

#include <algorithm>
#include <cctype>

namespace spectra::host {

namespace {
std::string percent_decode(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) &&
            std::isxdigit((unsigned char)s[i + 2])) {
            out.push_back(static_cast<char>(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16)));
            i += 2;
        } else if (s[i] == '+') {
            out.push_back(' ');
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

void parse_query(std::string_view q, std::map<std::string, std::string>& out) {
    while (!q.empty()) {
        auto amp = q.find('&');
        std::string_view pair = q.substr(0, amp);
        auto eq = pair.find('=');
        if (eq != std::string_view::npos)
            out[percent_decode(pair.substr(0, eq))] = percent_decode(pair.substr(eq + 1));
        else if (!pair.empty())
            out[percent_decode(pair)] = "";
        q = amp == std::string_view::npos ? std::string_view{} : q.substr(amp + 1);
    }
}
}  // namespace

HttpRequestBuffer::Status HttpRequestBuffer::feed(std::string_view chunk) {
    if (ready_) return Status::ready;
    data_.append(chunk);
    if (data_.size() > kMaxRequestBytes) return Status::too_large;

    auto head_end = data_.find("\r\n\r\n");
    if (head_end == std::string::npos) return Status::need_more;

    std::string_view head(data_.data(), head_end);
    auto line_end = head.find("\r\n");
    std::string_view request_line = head.substr(0, line_end);

    auto sp1 = request_line.find(' ');
    auto sp2 = request_line.rfind(' ');
    if (sp1 == std::string_view::npos || sp2 == sp1) return Status::bad;
    HttpRequest r;
    r.method = std::string(request_line.substr(0, sp1));
    std::string_view target = request_line.substr(sp1 + 1, sp2 - sp1 - 1);
    auto qmark = target.find('?');
    r.path = std::string(target.substr(0, qmark));
    if (qmark != std::string_view::npos) parse_query(target.substr(qmark + 1), r.query);

    std::size_t pos = line_end == std::string_view::npos ? head.size() : line_end + 2;
    while (pos < head.size()) {
        auto eol = head.find("\r\n", pos);
        std::string_view line = head.substr(pos, eol == std::string_view::npos ? head.size() - pos
                                                                               : eol - pos);
        auto colon = line.find(':');
        if (colon != std::string_view::npos) {
            std::string key(line.substr(0, colon));
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char c) { return std::tolower(c); });
            std::string_view val = line.substr(colon + 1);
            while (!val.empty() && val.front() == ' ') val.remove_prefix(1);
            r.headers[key] = std::string(val);
        }
        if (eol == std::string_view::npos) break;
        pos = eol + 2;
    }

    std::size_t body_len = 0;
    if (auto it = r.headers.find("content-length"); it != r.headers.end()) {
        try {
            body_len = static_cast<std::size_t>(std::stoull(it->second));
        } catch (...) {
            return Status::bad;
        }
    }
    if (body_len > kMaxRequestBytes) return Status::too_large;
    std::size_t body_start = head_end + 4;
    if (data_.size() - body_start < body_len) return Status::need_more;
    r.body = data_.substr(body_start, body_len);
    parsed_ = std::move(r);
    ready_ = true;
    return Status::ready;
}

HttpRequest HttpRequestBuffer::take() {
    ready_ = false;
    data_.clear();
    return std::move(parsed_);
}

}  // namespace spectra::host

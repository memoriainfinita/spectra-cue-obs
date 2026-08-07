// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/fs_capability.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace spectra::host {

CapabilityResult FsCapability::call(const CapabilityCall& c) {
    if (c.method != "list" && c.method != "read" && c.method != "write")
        return CapabilityResult::bad(kErrUnknownMethod);
    if (!c.args.contains("path") || !c.args["path"].is_string() ||
        c.args["path"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);
    const std::string path = c.args["path"].get<std::string>();

    if (c.method == "list") {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return CapabilityResult::bad(kErrNotFound);
        // Listing a file is a mistake in the plugin, not a refusal by the OS,
        // and answering "denied" would send it looking for a permission problem
        // that is not there.
        if (!std::filesystem::is_directory(path, ec)) return CapabilityResult::bad(kErrBadArgs);
        std::filesystem::directory_iterator it(path, ec);
        if (ec) return CapabilityResult::bad(kErrDenied);
        nlohmann::json entries = nlohmann::json::array();
        for (const auto& e : it) {
            std::error_code sec;
            const bool dir = e.is_directory(sec);
            entries.push_back({{"name", e.path().filename().string()},
                               {"dir", dir},
                               {"size", dir ? 0 : static_cast<long long>(e.file_size(sec))}});
        }
        return CapabilityResult::good(nlohmann::json{{"entries", std::move(entries)}});
    }

    // Everything below is asynchronous, so it needs somewhere to answer.
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);

    std::vector<char> payload;
    bool append = false;
    if (c.method == "write") {
        if (!c.args.contains("data") || !bytes_from_json(c.args["data"], payload))
            return CapabilityResult::bad(kErrBadArgs);
        if (c.args.contains("append")) {
            if (!c.args["append"].is_boolean()) return CapabilityResult::bad(kErrBadArgs);
            append = c.args["append"].get<bool>();
        }
    }

    const InFlight flight{c.client, c.plugin, c.ref};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        flights_.push_back(flight);
    }

    if (c.method == "read") {
        async_([this, flight, path] {
            std::error_code ec;
            if (!std::filesystem::exists(path, ec)) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrNotFound}});
                return;
            }
            const auto size = std::filesystem::file_size(path, ec);
            if (ec) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrDenied}});
                return;
            }
            if (size > kMaxReadBytes) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrTooLarge}});
                return;
            }
            std::ifstream f(path, std::ios::binary);
            if (!f) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrDenied}});
                return;
            }
            std::vector<char> buf(kChunkBytes);
            long long seq = 0;
            long long total = 0;
            while (f) {
                f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
                const std::streamsize got = f.gcount();
                if (got <= 0) break;
                // Checked between chunks, not only at the start: a panel can
                // leave halfway through a big file and the rest of the read is
                // then work nobody is waiting for.
                if (!alive(flight)) return;
                nlohmann::json data =
                    bytes_to_json(reinterpret_cast<const unsigned char*>(buf.data()),
                                  static_cast<std::size_t>(got));
                deliver(flight, {{"path", path}, {"seq", seq++}, {"data", std::move(data)}});
                total += got;
            }
            if (finish(flight))
                deliver(flight, {{"path", path}, {"eof", true}, {"total", total}});
        });
        return CapabilityResult::good();
    }

    async_([this, flight, path, payload, append] {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
        std::ofstream f(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
        if (!f) {
            if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrDenied}});
            return;
        }
        if (!payload.empty()) f.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        f.flush();
        const bool bad = !f;
        if (!finish(flight)) return;
        if (bad) deliver(flight, {{"path", path}, {"error", kErrDenied}});
        else deliver(flight, {{"path", path}, {"written", static_cast<long long>(payload.size())}});
    });
    return CapabilityResult::good();
}

// The ownership check is the caller's now: a read delivers many times and only
// the last of them may consume the flight.
void FsCapability::deliver(const InFlight& f, nlohmann::json payload) {
    if (!sink_) return;
    sink_(f.client, nlohmann::json{{"type", "plugin_event"},
                                   {"plugin", f.plugin},
                                   {"capability", "fs"},
                                   {"ref", f.ref},
                                   {"payload", std::move(payload)}});
}

bool FsCapability::alive(const InFlight& f) {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::any_of(flights_.begin(), flights_.end(), [&](const InFlight& x) {
        return x.client == f.client && x.plugin == f.plugin && x.ref == f.ref;
    });
}

bool FsCapability::finish(const InFlight& f) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(flights_.begin(), flights_.end(), [&](const InFlight& x) {
        return x.client == f.client && x.plugin == f.plugin && x.ref == f.ref;
    });
    if (it == flights_.end()) return false;
    flights_.erase(it);
    return true;
}

void FsCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return (client.empty() || f.client == client) &&
                                             (plugin.empty() || f.plugin == plugin);
                                  }),
                   flights_.end());
}

void FsCapability::close_ref(const std::string& client, const std::string& plugin,
                             const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return f.client == client && f.plugin == plugin &&
                                             f.ref == ref;
                                  }),
                   flights_.end());
}

// Anything still queued on the worker pool will find no flight and deliver
// nothing. The pool itself is drained by the module before the bridge goes
// away (plugin_main.cpp); this is the half that does not depend on that order.
FsCapability::~FsCapability() {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.clear();
}

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <string>

#include <spectra/clock.h>

namespace spectra {

// Execution log with engine timestamps. The host decides the sink
// (file, OBS log...). Reconstructing a failed show from these lines
// must be possible (spec §5).
class Logger {
public:
    using Sink = std::function<void(const std::string& line)>;
    explicit Logger(Sink sink) : sink_(std::move(sink)) {}
    void log(Ms time, const std::string& msg) {
        if (sink_) sink_("[" + std::to_string(time.count()) + "ms] " + msg);
    }

private:
    Sink sink_;
};

}  // namespace spectra

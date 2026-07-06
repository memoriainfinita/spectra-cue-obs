// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <map>
#include <string>

#include <spectra/events.h>

namespace spectra::host {

// One SSE frame per core event. ids are sequential and informational only:
// Last-Event-ID is ignored, reconnection always resyncs via snapshot (spec).
std::string sse_frame(const spectra::Event& e, std::uint64_t id);

// cue_progress and bus_level at most every 100 ms per key (cue id / bus id;
// Event.time is engine time); everything else passes. Owned by the transport,
// used on the server thread.
class ProgressThrottle {
public:
    bool allow(const spectra::Event& e);

private:
    std::map<std::string, spectra::Ms> last_;
};

}  // namespace spectra::host

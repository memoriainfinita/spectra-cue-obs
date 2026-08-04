// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <map>
#include <string>

#include <spectra/events.h>

namespace spectra::host {

// The SSE envelope, given an already serialized payload. The core's Event is
// not the only thing that travels this stream: the plugin system pushes frames
// the core neither produces nor understands, and widening spectra::Event to
// carry them would put panel concerns inside the engine's vocabulary.
std::string sse_frame_json(const std::string& data, std::uint64_t id);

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

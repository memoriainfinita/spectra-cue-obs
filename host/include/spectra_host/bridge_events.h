// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <map>
#include <string>

#include <nlohmann/json.hpp>
#include <spectra/events.h>

namespace spectra::host {

// Serialization for anything that leaves the process. Invalid UTF-8 is replaced,
// never raised: dump() defaults to strict, and every call site is on the Qt
// thread inside a queued lambda where a throw is std::terminate. The bytes that
// reach here come from the core's messages, from a plugin's payloads and from
// whatever a remote endpoint answered, so none of them can be trusted to be
// valid UTF-8. This is a net, not a way to carry bytes: a payload that is
// actually binary has to say so in its own shape.
std::string dump_for_wire(const nlohmann::json& j);

// Everything written the moment an SSE stream opens: the headers and one comment
// line. The comment is not decoration. Firefox and Safari do not fire
// EventSource 'open' until the response body starts producing bytes, and the
// panel asks for its first snapshot from onOpen, so a stream that stays silent
// until the first real event leaves those browsers with no show on screen —
// reloading does not help, because every load behaves the same. Chrome fires on
// the headers alone, which is why this went unnoticed.
std::string sse_open_preamble();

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

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// MIDI for plugins: raw bytes to a port by name, the port list, and a raw input
// tap. Output is posted to the engine thread because that is where the seam
// says every send happens, so the panel is told "queued", not "sent".
class MidiCapability : public Capability {
public:
    using Ports = std::function<std::vector<std::string>()>;
    using EnginePost = std::function<void(std::function<void()>)>;
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    // The sink has NO default on purpose: a capability built without one would
    // accept listen() and then drop every event in silence.
    MidiCapability(MidiSender* sender, Ports ports, EnginePost post, EventSink sink)
        : sender_(sender), ports_(std::move(ports)), post_(std::move(post)),
          sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    // Called from the input tap, on the RtMidi thread. The sink is what hops to
    // Qt (BridgeServer::push_plugin_event does it), not this.
    void on_raw_midi(const std::string& port, const std::vector<std::byte>& bytes);
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Listener {
        std::string client;
        std::string plugin;
        std::string ref;
        std::string port;   // empty = every port
    };

    MidiSender* sender_;
    Ports ports_;
    EnginePost post_;
    EventSink sink_;
    std::vector<Listener> listeners_;
    std::mutex mutex_;   // the tap thread reads while the Qt thread mutates
};

}  // namespace spectra::host

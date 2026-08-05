// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// MIDI for plugins: raw bytes to a port by name and the port list. Output is
// posted to the engine thread because that is where the seam says every send
// happens, so the panel is told "queued", not "sent".
class MidiCapability : public Capability {
public:
    using Ports = std::function<std::vector<std::string>()>;
    using EnginePost = std::function<void(std::function<void()>)>;

    MidiCapability(MidiSender* sender, Ports ports, EnginePost post)
        : sender_(sender), ports_(std::move(ports)), post_(std::move(post)) {}
    CapabilityResult call(const CapabilityCall& c) override;

private:
    MidiSender* sender_;
    Ports ports_;
    EnginePost post_;
};

}  // namespace spectra::host

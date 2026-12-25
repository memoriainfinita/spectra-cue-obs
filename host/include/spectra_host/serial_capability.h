// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/serial_port.h>

namespace spectra::host {

// The paths open accepts: COM3 on Windows, /dev/cu.* on macOS. Both are compiled
// everywhere so that both are tested; the capability uses its own system's.
bool valid_com_path(const std::string& in, std::string& out);
bool valid_cu_path(const std::string& in, std::string& out);

// Serial for plugins: projectors, dongles, motor controllers -- the parked half
// of show control that never moved to a network socket. Loopback-only, because
// it is a device on this machine and not a thing on the network.
//
// list and open are synchronous because both are bounded; write is not, so it
// answers on the ref (the rule FsCapability already follows). What stays
// synchronous is the refusal: a bad argument, an unknown ref and a port that is
// not open are all decided here without touching the wire.
class SerialCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    SerialCapability(SerialPortFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Port {
        // Three states and not two: a row that has not opened yet and a row
        // whose device is gone are both unusable for writing, but only the
        // first still holds a claim on the path.
        enum class State { pending, open, closed };
        std::string client;
        std::string plugin;
        std::string ref;
        std::string path;
        State state{State::pending};
        std::unique_ptr<SerialPort> port;
    };

    CapabilityResult do_list(const CapabilityCall& c);
    CapabilityResult do_open(const CapabilityCall& c);
    CapabilityResult do_write(const CapabilityCall& c);
    void deliver(const std::string& client, const std::string& plugin, const std::string& ref,
                 nlohmann::json payload);

    SerialPortFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Port>> ports_;
    std::mutex mutex_;
};

}  // namespace spectra::host

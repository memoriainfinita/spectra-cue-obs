// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct SerialEvent {
    enum class Kind { open, data, closed };
    Kind kind{Kind::open};
    std::vector<unsigned char> data;   // kind == data
    std::string error;                 // kind == closed, empty for a clean close
};

// What a port is configured with. Defaults are the ones a piece of show gear is
// most likely to want if the plugin says nothing.
struct SerialConfig {
    int baud{9600};
    int data_bits{8};
    std::string parity{"none"};   // none | even | odd
    int stop_bits{1};             // 1 | 2
    std::string flow{"none"};     // none | hardware | software
};

struct SerialPortInfo {
    std::string path;   // COM3
    std::string name;   // descriptive; falls back to path, never empty
};

// One serial port. open() returns immediately: CreateFile has no asynchronous
// form, so the real implementation opens on its own reader thread and the answer
// comes back as an event like every other slow thing in this phase.
//
// write() is synchronous but bounded: the implementation caps how long it will
// wait, because a device holding flow control off would otherwise block the Qt
// thread. On expiry it sets error to "timeout" and part of the bytes may already
// be on the wire; anything else that goes wrong sets "closed".
class SerialPort {
public:
    virtual ~SerialPort() = default;
    virtual void open(const std::string& path, const SerialConfig& cfg) = 0;
    virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual void on_event(std::function<void(const SerialEvent&)> h) = 0;
};

// Enumeration lives here rather than in the capability because the capability is
// compiled into the test target, which links neither Win32 nor Qt.
class SerialPortFactory {
public:
    virtual ~SerialPortFactory() = default;
    virtual std::unique_ptr<SerialPort> create() = 0;
    virtual std::vector<SerialPortInfo> list() = 0;
};

}  // namespace spectra::host

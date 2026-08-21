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
// write_async() returns immediately too, and for the same reason: the write is
// bounded but the bound is 2000 ms plus a millisecond a byte, which is over a
// minute at the 64 KB ceiling. Waiting for that on the caller's thread is what
// froze the bridge (s102, remeasured s103: a request issued inside a 2011 ms
// write took 1810 ms).
//
// done reports what reached the wire: "timeout" means the bound expired and part
// of the bytes are already out, so the plugin has to resync; "closed" means the
// port is gone. It is called on the thread the implementation writes from, so a
// real port marshals it to the Qt thread first. It may never be called at all --
// a port torn down with a write still queued drops it, because the only thing
// that could hear the answer is going away with it.
class SerialPort {
public:
    virtual ~SerialPort() = default;
    virtual void open(const std::string& path, const SerialConfig& cfg) = 0;
    virtual void write_async(std::vector<unsigned char> data,
                             std::function<void(bool ok, const std::string& error)> done) = 0;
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

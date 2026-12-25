// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <QObject>

#include <spectra_host/serial_port.h>

#include "serial_device.h"

namespace spectra::host {

// A serial port with two dedicated threads of its own, one reading and one writing.
//
// Neither is ever the global pool: FsCapability is handed a runner backed by
// QThreadPool, and reusing it here would park a pool thread on a blocking read
// for as long as the port is open, starving the work it was meant for. The
// writer is the same argument at a smaller scale -- a write is bounded, but its
// bound is 2000 ms plus a millisecond a byte, which is over a minute of pool
// thread at the 64 KB ceiling.
//
// Events are marshalled to the Qt thread, where every other capability's
// delivery already runs. The destructor cancels and joins before anything else
// is released: Qt drops queued events aimed at a dead object, but that says
// nothing about a thread still running while the object is being destroyed.
//
// PRECONDITION, and it is invisible: this object must be constructed on the Qt
// thread. A queued invokeMethod delivers into the thread the object lives in,
// so one built anywhere else would post events into a thread with no event loop
// and every single one would be silently lost. It holds today because
// SerialCapability::do_open calls the factory, and capability dispatch runs on
// the Qt thread.
class RealSerialPort : public QObject, public SerialPort {
    Q_OBJECT
public:
    RealSerialPort();
    ~RealSerialPort() override;
    void open(const std::string& path, const SerialConfig& cfg) override;
    void write_async(std::vector<unsigned char> data,
                     std::function<void(bool, const std::string&)> done) override;
    void on_event(std::function<void(const SerialEvent&)> h) override;

private:
    struct WriteJob {
        std::vector<unsigned char> data;
        std::function<void(bool, const std::string&)> done;
    };

    void run(std::string path, SerialConfig cfg);
    // Drains the queue one job at a time. A queue and not a thread per write:
    // bytes handed over in order have to reach the wire in that order, and two
    // threads on one device would decide that by racing.
    void write_loop();
    bool write_blocking(const std::vector<unsigned char>& data, std::string& error);
    void finish_write(std::function<void(bool, const std::string&)> done, bool ok,
                      std::string error);
    void emit_event(const SerialEvent& e);
    void close_device();

    std::unique_ptr<SerialDevice> device_;
    bool open_{false};   // guarded by write_mutex_
    std::thread reader_;
    std::thread writer_;
    std::mutex write_mutex_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<WriteJob> queue_;
    std::atomic<bool> stop_{false};
    std::function<void(const SerialEvent&)> handler_;
};

class RealSerialPortFactory : public SerialPortFactory {
public:
    std::unique_ptr<SerialPort> create() override;
    std::vector<SerialPortInfo> list() override;
};

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <QObject>
#include <windows.h>

#include <spectra_host/serial_port.h>

namespace spectra::host {

// A COM port with one dedicated reader thread.
//
// The thread is its own and never the global pool: FsCapability is handed a
// runner backed by QThreadPool, and reusing it here would park a pool thread on
// a blocking read for as long as the port is open, starving the work it was
// meant for.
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
    bool write(const std::vector<unsigned char>& data, std::string& error) override;
    void on_event(std::function<void(const SerialEvent&)> h) override;

private:
    void run(std::string path, SerialConfig cfg);
    void emit_event(const SerialEvent& e);
    void close_handle();

    HANDLE handle_{INVALID_HANDLE_VALUE};
    HANDLE cancel_{nullptr};
    std::thread reader_;
    std::mutex write_mutex_;
    std::atomic<bool> stop_{false};
    std::function<void(const SerialEvent&)> handler_;
};

class RealSerialPortFactory : public SerialPortFactory {
public:
    std::unique_ptr<SerialPort> create() override;
    std::vector<SerialPortInfo> list() override;
};

}  // namespace spectra::host

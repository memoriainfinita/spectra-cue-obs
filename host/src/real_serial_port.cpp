// SPDX-License-Identifier: GPL-3.0
#include "real_serial_port.h"

#include <QMetaObject>

namespace spectra::host {

RealSerialPort::RealSerialPort() : device_(make_serial_device()) {
    // Started here and not in open(): a write can be queued against a port whose
    // open is still in flight, and a job with nobody to drain it would sit
    // there forever rather than come back as "closed".
    writer_ = std::thread(&RealSerialPort::write_loop, this);
}

RealSerialPort::~RealSerialPort() {
    {
        // Under the queue mutex, or the writer can check stop_, miss this, and
        // then sleep through the notify.
        std::lock_guard<std::mutex> lock(queue_mutex_);
        stop_ = true;
    }
    device_->cancel();
    queue_cv_.notify_all();
    if (writer_.joinable()) writer_.join();
    if (reader_.joinable()) reader_.join();
    close_device();
}

void RealSerialPort::close_device() {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (!open_) return;
    device_->close();
    open_ = false;
}

void RealSerialPort::on_event(std::function<void(const SerialEvent&)> h) {
    handler_ = std::move(h);
}

void RealSerialPort::emit_event(const SerialEvent& e) {
    QMetaObject::invokeMethod(this, [this, e]() {
        if (handler_) handler_(e);
    }, Qt::QueuedConnection);
}

void RealSerialPort::open(const std::string& path, const SerialConfig& cfg) {
    reader_ = std::thread(&RealSerialPort::run, this, path, cfg);
}

void RealSerialPort::run(std::string path, SerialConfig cfg) {
    std::string error = device_->open(path, cfg);
    if (!error.empty()) {
        emit_event(SerialEvent{SerialEvent::Kind::closed, {}, error});
        return;
    }
    {
        std::lock_guard<std::mutex> lock(write_mutex_);
        open_ = true;   // published before the announcement, so a write that
                        // follows the open event finds it
    }
    emit_event(SerialEvent{SerialEvent::Kind::open, {}, ""});

    std::vector<unsigned char> bytes;
    while (!stop_ && device_->read(bytes, error))
        if (!bytes.empty()) emit_event(SerialEvent{SerialEvent::Kind::data, bytes, ""});

    // The device goes before the announcement: a closed event has to mean this
    // port no longer holds the device, or the table that reads it hands the path
    // to a second owner while this one is still open.
    close_device();
    if (!stop_) emit_event(SerialEvent{SerialEvent::Kind::closed, {}, error});
}

void RealSerialPort::write_async(std::vector<unsigned char> data,
                                 std::function<void(bool, const std::string&)> done) {
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        queue_.push_back(WriteJob{std::move(data), std::move(done)});
    }
    queue_cv_.notify_one();
}

void RealSerialPort::write_loop() {
    for (;;) {
        WriteJob job;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            queue_cv_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            // Whatever is still queued is dropped without an answer, on purpose:
            // the port is being torn down, and the capability that would deliver
            // the answer is going with it.
            if (stop_) return;
            job = std::move(queue_.front());
            queue_.pop_front();
        }
        std::string error;
        const bool ok = write_blocking(job.data, error);
        finish_write(std::move(job.done), ok, std::move(error));
    }
}

void RealSerialPort::finish_write(std::function<void(bool, const std::string&)> done, bool ok,
                                  std::string error) {
    if (!done) return;
    // Same crossing the events make, and for the same reason: capability
    // delivery runs on the Qt thread. Qt drops a queued call whose object died
    // first, which is what makes a port torn down mid-write safe here.
    QMetaObject::invokeMethod(this, [done = std::move(done), ok, error = std::move(error)] {
        done(ok, error);
    }, Qt::QueuedConnection);
}

bool RealSerialPort::write_blocking(const std::vector<unsigned char>& data, std::string& error) {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (!open_) {
        error = "closed";
        return false;
    }
    return device_->write(data, error);
}

std::unique_ptr<SerialPort> RealSerialPortFactory::create() {
    return std::make_unique<RealSerialPort>();
}

std::vector<SerialPortInfo> RealSerialPortFactory::list() { return list_serial_ports(); }

}  // namespace spectra::host

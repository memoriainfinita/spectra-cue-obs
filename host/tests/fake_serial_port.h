// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/serial_port.h>

namespace spectra::host {

struct FakeSerialState {
    struct Opened {
        std::string path;
        SerialConfig cfg;
    };
    std::vector<Opened> opens;
    std::vector<std::vector<unsigned char>> writes;
    std::vector<std::function<void(const SerialEvent&)>> handlers;
    std::vector<SerialPortInfo> ports{{"COM3", "Test port (COM3)"}};
    std::string write_error;   // non-empty makes the next write fail with it

    // Drives the port the way the device would.
    void fire(std::size_t idx, const SerialEvent& e) {
        if (idx < handlers.size() && handlers[idx]) handlers[idx](e);
    }
};

class FakeSerialPort : public SerialPort {
public:
    FakeSerialPort(FakeSerialState* st, std::size_t idx) : st_(st), idx_(idx) {}
    void open(const std::string& path, const SerialConfig& cfg) override {
        st_->opens.push_back({path, cfg});
    }
    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        if (!st_->write_error.empty()) { error = st_->write_error; return false; }
        st_->writes.push_back(data);
        return true;
    }
    void on_event(std::function<void(const SerialEvent&)> h) override {
        if (st_->handlers.size() <= idx_) st_->handlers.resize(idx_ + 1);
        st_->handlers[idx_] = std::move(h);
    }

private:
    FakeSerialState* st_;
    std::size_t idx_;
};

class FakeSerialPortFactory : public SerialPortFactory {
public:
    explicit FakeSerialPortFactory(FakeSerialState* st) : st_(st) {}
    std::unique_ptr<SerialPort> create() override {
        return std::make_unique<FakeSerialPort>(st_, next_++);
    }
    std::vector<SerialPortInfo> list() override { return st_->ports; }

private:
    FakeSerialState* st_;
    std::size_t next_{0};
};

}  // namespace spectra::host

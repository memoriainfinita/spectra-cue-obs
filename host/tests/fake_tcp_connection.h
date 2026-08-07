// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/tcp_connection.h>

namespace spectra::host {

struct FakeTcpState {
    struct Attempt {
        std::string host;
        int port;
    };
    std::vector<Attempt> attempts;
    std::vector<std::vector<unsigned char>> writes;
    std::vector<std::function<void(const TcpEvent&)>> handlers;
    bool write_fails{false};

    // Drives the connection the way the socket would.
    void fire(std::size_t idx, const TcpEvent& e) {
        if (idx < handlers.size() && handlers[idx]) handlers[idx](e);
    }
};

class FakeTcpConnection : public TcpConnection {
public:
    FakeTcpConnection(FakeTcpState* st, std::size_t idx) : st_(st), idx_(idx) {}
    void connect_to(const std::string& host, int port) override {
        st_->attempts.push_back({host, port});
    }
    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        if (st_->write_fails) { error = "closed"; return false; }
        st_->writes.push_back(data);
        return true;
    }
    void on_event(std::function<void(const TcpEvent&)> h) override {
        if (st_->handlers.size() <= idx_) st_->handlers.resize(idx_ + 1);
        st_->handlers[idx_] = std::move(h);
    }

private:
    FakeTcpState* st_;
    std::size_t idx_;
};

class FakeTcpConnectionFactory : public TcpConnectionFactory {
public:
    explicit FakeTcpConnectionFactory(FakeTcpState* st) : st_(st) {}
    std::unique_ptr<TcpConnection> create() override {
        return std::make_unique<FakeTcpConnection>(st_, next_++);
    }

private:
    FakeTcpState* st_;
    std::size_t next_{0};
};

}  // namespace spectra::host

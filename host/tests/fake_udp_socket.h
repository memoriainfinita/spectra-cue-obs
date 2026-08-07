// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/udp_socket.h>

namespace spectra::host {

struct FakeUdpState {
    struct Sent {
        std::string host;
        int port;
        std::vector<unsigned char> data;
    };
    std::vector<Sent> sent;
    std::vector<int> bound_ports;
    std::vector<std::string> joined;
    std::vector<std::string> ifaces;
    bool broadcast{false};
    // Set to make the next bind fail, the way a port already taken by another
    // process would.
    std::string bind_error;
    UdpSocket::Receiver receiver;
};

class FakeUdpSocket : public UdpSocket {
public:
    explicit FakeUdpSocket(FakeUdpState* st) : st_(st) {}
    bool bind(int port, const std::string& iface, std::string& error) override {
        if (!st_->bind_error.empty()) { error = st_->bind_error; return false; }
        st_->bound_ports.push_back(port);
        st_->ifaces.push_back(iface);
        return true;
    }
    bool send(const std::string& host, int port, const std::vector<unsigned char>& data,
              std::string& error) override {
        (void)error;
        st_->sent.push_back({host, port, data});
        return true;
    }
    bool join(const std::string& group, const std::string& iface, std::string& error) override {
        (void)iface;
        (void)error;
        st_->joined.push_back(group);
        return true;
    }
    bool leave(const std::string& group, std::string& error) override {
        (void)error;
        st_->joined.erase(std::remove(st_->joined.begin(), st_->joined.end(), group),
                          st_->joined.end());
        return true;
    }
    void set_broadcast(bool on) override { st_->broadcast = on; }
    void on_datagram(Receiver r) override { st_->receiver = std::move(r); }

private:
    FakeUdpState* st_;
};

class FakeUdpSocketFactory : public UdpSocketFactory {
public:
    explicit FakeUdpSocketFactory(FakeUdpState* st) : st_(st) {}
    std::unique_ptr<UdpSocket> create() override {
        ++created;
        return std::make_unique<FakeUdpSocket>(st_);
    }
    int created{0};

private:
    FakeUdpState* st_;
};

}  // namespace spectra::host

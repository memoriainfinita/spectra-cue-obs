// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>

#include <QHostAddress>
#include <QObject>
#include <QUdpSocket>

#include <spectra_host/udp_socket.h>

namespace spectra::host {

// The Qt half of the udp capability. Lives on the Qt thread, which is where
// capability dispatch already runs, so readyRead arrives on the same loop that
// serves the bridge and no extra thread is introduced. Delivery is handed to
// the sink, which hops to the batching queue.
class RealUdpSocket : public QObject, public UdpSocket {
    Q_OBJECT
public:
    RealUdpSocket();
    ~RealUdpSocket() override;
    bool bind(int port, const std::string& iface, std::string& error) override;
    bool send(const std::string& host, int port, const std::vector<unsigned char>& data,
              std::string& error) override;
    bool join(const std::string& group, const std::string& iface, std::string& error) override;
    bool leave(const std::string& group, std::string& error) override;
    void set_broadcast(bool on) override;
    void on_datagram(Receiver r) override;

private:
    void drain();

    QUdpSocket sock_;
    Receiver receiver_;
};

class RealUdpSocketFactory : public UdpSocketFactory {
public:
    std::unique_ptr<UdpSocket> create() override;
};

}  // namespace spectra::host

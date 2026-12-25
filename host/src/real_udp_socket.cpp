// SPDX-License-Identifier: GPL-3.0
// winsock2 before anything that might pull in windows.h: including them the
// other way round is the classic winsock 1/2 redefinition clash.
#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#endif

#include "real_udp_socket.h"

#include <QNetworkDatagram>
#include <QNetworkInterface>

namespace spectra::host {

RealUdpSocket::RealUdpSocket() {
    connect(&sock_, &QUdpSocket::readyRead, this, &RealUdpSocket::drain);
}

RealUdpSocket::~RealUdpSocket() {
    receiver_ = nullptr;   // the capability is going away; do not call back into it
}

bool RealUdpSocket::bind(int port, const std::string& iface, std::string& error) {
    QHostAddress addr = iface.empty() ? QHostAddress(QHostAddress::AnyIPv4)
                                      : QHostAddress(QString::fromStdString(iface));
    if (!iface.empty() && addr.isNull()) {
        error = "bad interface address";
        return false;
    }
    // ShareAddress is what lets several receivers sit on a multicast port, which
    // is how sACN is normally consumed. Exclusive ownership of a unicast port is
    // enforced by the capability's own table instead.
    if (!sock_.bind(addr, static_cast<quint16>(port),
                    QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

bool RealUdpSocket::send(const std::string& host, int port,
                         const std::vector<unsigned char>& data, std::string& error) {
    QHostAddress addr(QString::fromStdString(host));
    if (addr.isNull()) {
        error = "bad host address";
        return false;
    }
    const qint64 n = sock_.writeDatagram(reinterpret_cast<const char*>(data.data()),
                                         static_cast<qint64>(data.size()), addr,
                                         static_cast<quint16>(port));
    if (n < 0) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

bool RealUdpSocket::join(const std::string& group, const std::string& iface,
                         std::string& error) {
    QHostAddress g(QString::fromStdString(group));
    if (g.isNull()) {
        error = "bad group address";
        return false;
    }
    bool ok = false;
    if (iface.empty()) {
        ok = sock_.joinMulticastGroup(g);
    } else {
        // Named by local address, the same way bind names it: a lighting NIC is
        // known by its address, not by its adapter index.
        for (const QNetworkInterface& ni : QNetworkInterface::allInterfaces()) {
            for (const QNetworkAddressEntry& e : ni.addressEntries()) {
                if (e.ip().toString() == QString::fromStdString(iface)) {
                    ok = sock_.joinMulticastGroup(g, ni);
                    break;
                }
            }
            if (ok) break;
        }
    }
    if (!ok) error = sock_.errorString().toStdString();
    return ok;
}

bool RealUdpSocket::leave(const std::string& group, std::string& error) {
    QHostAddress g(QString::fromStdString(group));
    if (g.isNull()) {
        error = "bad group address";
        return false;
    }
    if (!sock_.leaveMulticastGroup(g)) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

void RealUdpSocket::set_broadcast(bool on) {
    // SO_BROADCAST has no Qt socket option and is not guaranteed to be set for
    // you: without it a write to a broadcast address fails outright on Windows,
    // which is the whole Art-Net case failing quietly.
    //
    // The descriptor has to exist for setsockopt to have anything to act on,
    // which is why the capability binds every sender socket, port 0 when no
    // interface was named.
    const qintptr fd = sock_.socketDescriptor();
    if (fd == -1) return;
    const int flag = on ? 1 : 0;
#ifdef _WIN32
    ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_BROADCAST,
                 reinterpret_cast<const char*>(&flag), sizeof(flag));
#else
    ::setsockopt(static_cast<int>(fd), SOL_SOCKET, SO_BROADCAST, &flag, sizeof(flag));
#endif
}

void RealUdpSocket::on_datagram(Receiver r) { receiver_ = std::move(r); }

void RealUdpSocket::drain() {
    while (sock_.hasPendingDatagrams()) {
        QNetworkDatagram dg = sock_.receiveDatagram();
        if (!receiver_) continue;
        const QByteArray& bytes = dg.data();
        std::vector<unsigned char> data(bytes.begin(), bytes.end());
        receiver_(UdpEndpoint{dg.senderAddress().toString().toStdString(),
                              static_cast<int>(dg.senderPort())},
                  data);
    }
}

std::unique_ptr<UdpSocket> RealUdpSocketFactory::create() {
    return std::make_unique<RealUdpSocket>();
}

}  // namespace spectra::host

// SPDX-License-Identifier: GPL-3.0
#include "real_tcp_connection.h"

namespace spectra::host {

RealTcpConnection::RealTcpConnection() {
    connect(&sock_, &QTcpSocket::connected, this, [this] {
        emit_event(TcpEvent{TcpEvent::Kind::connected, {}, ""});
    });
    connect(&sock_, &QTcpSocket::readyRead, this, [this] {
        const QByteArray bytes = sock_.readAll();
        if (bytes.isEmpty()) return;
        TcpEvent e;
        e.kind = TcpEvent::Kind::data;
        e.data.assign(bytes.begin(), bytes.end());
        emit_event(e);
    });
    connect(&sock_, &QTcpSocket::disconnected, this, [this] { emit_closed(""); });
    connect(&sock_, &QAbstractSocket::errorOccurred, this,
            [this](QAbstractSocket::SocketError) {
                // A refused connection never reaches disconnected, so without
                // this a plugin waiting on connect would wait forever.
                emit_closed(sock_.errorString().toStdString());
            });
}

RealTcpConnection::~RealTcpConnection() {
    handler_ = nullptr;   // the capability is going away; do not call back into it
    sock_.abort();
}

// A connection that was up and is then reset fires BOTH errorOccurred and
// disconnected, so the naive version handed the plugin two closes for one
// socket and any state machine reading them saw a close it never opened.
void RealTcpConnection::emit_closed(const std::string& error) {
    if (closed_) return;
    closed_ = true;
    emit_event(TcpEvent{TcpEvent::Kind::closed, {}, error});
}

void RealTcpConnection::connect_to(const std::string& host, int port) {
    sock_.connectToHost(QString::fromStdString(host), static_cast<quint16>(port));
}

bool RealTcpConnection::write(const std::vector<unsigned char>& data, std::string& error) {
    if (sock_.state() != QAbstractSocket::ConnectedState) {
        error = "not connected";
        return false;
    }
    const qint64 n = sock_.write(reinterpret_cast<const char*>(data.data()),
                                 static_cast<qint64>(data.size()));
    if (n < 0) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

void RealTcpConnection::on_event(std::function<void(const TcpEvent&)> h) {
    handler_ = std::move(h);
}

void RealTcpConnection::emit_event(const TcpEvent& e) {
    if (handler_) handler_(e);
}

std::unique_ptr<TcpConnection> RealTcpConnectionFactory::create() {
    return std::make_unique<RealTcpConnection>();
}

}  // namespace spectra::host

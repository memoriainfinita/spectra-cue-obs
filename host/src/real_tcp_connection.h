// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>

#include <QObject>
#include <QTcpSocket>

#include <spectra_host/tcp_connection.h>

namespace spectra::host {

// QTcpSocket is already asynchronous: connectToHost returns at once and the
// outcome arrives as a signal. That is exactly the shape the seam asks for, so
// there is no worker thread here -- the Qt event loop is the worker.
class RealTcpConnection : public QObject, public TcpConnection {
    Q_OBJECT
public:
    RealTcpConnection();
    ~RealTcpConnection() override;
    void connect_to(const std::string& host, int port) override;
    bool write(const std::vector<unsigned char>& data, std::string& error) override;
    void on_event(std::function<void(const TcpEvent&)> h) override;

private:
    void emit_event(const TcpEvent& e);
    void emit_closed(const std::string& error);

    QTcpSocket sock_;
    std::function<void(const TcpEvent&)> handler_;
    bool closed_{false};   // a reset socket signals twice; the plugin hears once
};

class RealTcpConnectionFactory : public TcpConnectionFactory {
public:
    std::unique_ptr<TcpConnection> create() override;
};

}  // namespace spectra::host

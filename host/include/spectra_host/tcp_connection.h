// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct TcpEvent {
    enum class Kind { connected, data, closed };
    Kind kind{Kind::connected};
    std::vector<unsigned char> data;   // kind == data
    std::string error;                 // kind == closed, empty for a clean close
};

// One outbound TCP connection. connect_to returns immediately: name resolution
// plus a handshake on the Qt thread is exactly the freeze this phase exists to
// avoid, so the answer comes back as an event like every other slow thing here.
class TcpConnection {
public:
    virtual ~TcpConnection() = default;
    virtual void connect_to(const std::string& host, int port) = 0;
    virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual void on_event(std::function<void(const TcpEvent&)> h) = 0;
};

class TcpConnectionFactory {
public:
    virtual ~TcpConnectionFactory() = default;
    virtual std::unique_ptr<TcpConnection> create() = 0;
};

}  // namespace spectra::host

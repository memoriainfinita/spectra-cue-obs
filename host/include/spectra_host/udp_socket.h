// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct UdpEndpoint {
    std::string host;
    int port{0};
};

// One UDP socket. Not the one OSC uses: the OSC sender builds a socket on the
// stack per send and never binds, so it cannot receive, and its send path
// resolves a named show destination a plugin does not have. This is a socket a
// plugin owns by ref for as long as it wants it.
class UdpSocket {
public:
    virtual ~UdpSocket() = default;
    // iface empty means the default route. A booth with a separate lighting NIC
    // needs to say which one, or a broadcast leaves by whichever the OS picked.
    virtual bool bind(int port, const std::string& iface, std::string& error) = 0;
    virtual bool send(const std::string& host, int port,
                      const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual bool join(const std::string& group, const std::string& iface,
                      std::string& error) = 0;
    virtual bool leave(const std::string& group, std::string& error) = 0;
    virtual void set_broadcast(bool on) = 0;
    using Receiver =
        std::function<void(const UdpEndpoint& from, const std::vector<unsigned char>& data)>;
    virtual void on_datagram(Receiver r) = 0;
};

class UdpSocketFactory {
public:
    virtual ~UdpSocketFactory() = default;
    virtual std::unique_ptr<UdpSocket> create() = 0;
};

}  // namespace spectra::host

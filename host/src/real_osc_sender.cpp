// SPDX-License-Identifier: GPL-3.0
#include "real_osc_sender.h"

#include <QUdpSocket>

namespace spectra::host {

void RealOscSender::set_destinations(const std::vector<spectra::OscDestination>& dests) {
    map_.clear();
    for (const auto& d : dests) {
        Endpoint e;
        e.valid = e.addr.setAddress(QString::fromStdString(d.host));  // IP literal only
        e.port = static_cast<quint16>(d.port);
        map_[d.id] = e;
    }
}

std::string RealOscSender::send(const std::string& dest_id, const std::vector<std::byte>& datagram) {
    auto it = map_.find(dest_id);
    if (it == map_.end() || !it->second.valid) return "unknown destination '" + dest_id + "'";
    QUdpSocket socket;   // local: created + destroyed on this (engine) thread
    // Nobody answers a datagram, but the system can refuse to send it: no route,
    // or on macOS an OBS without permission for the local network.
    const qint64 sent = socket.writeDatagram(reinterpret_cast<const char*>(datagram.data()),
                                             static_cast<qint64>(datagram.size()),
                                             it->second.addr, it->second.port);
    if (sent >= 0) return {};
    return it->second.addr.toString().toStdString() + ":" + std::to_string(it->second.port) +
           " -> " + socket.errorString().toStdString();
}

}  // namespace spectra::host

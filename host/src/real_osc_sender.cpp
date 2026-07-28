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

bool RealOscSender::send(const std::string& dest_id, const std::vector<std::byte>& datagram) {
    auto it = map_.find(dest_id);
    if (it == map_.end() || !it->second.valid) return false;
    QUdpSocket socket;   // local: created + destroyed on this (engine) thread
    socket.writeDatagram(reinterpret_cast<const char*>(datagram.data()),
                         static_cast<qint64>(datagram.size()),
                         it->second.addr, it->second.port);
    return true;
}

}  // namespace spectra::host

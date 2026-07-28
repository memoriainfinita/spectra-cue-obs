// SPDX-License-Identifier: GPL-3.0
#include "real_trigger_input.h"

#include <RtMidi.h>

#include <obs-module.h>
#include <plugin-support.h>   // obs_log

#include <spectra_host/midi_parse.h>
#include <spectra_host/osc_message.h>

namespace spectra::host {

RealTriggerInput::RealTriggerInput(int osc_port, QObject* parent)
    : QObject(parent), osc_port_(osc_port) {}

RealTriggerInput::~RealTriggerInput() { stop(); }

void RealTriggerInput::start() {
    // OSC: bind to AnyIPv4 so LAN senders (e.g. tablets) reach it. On failure,
    // leave the socket down and log — a known port cannot fall back to ephemeral.
    socket_ = new QUdpSocket(this);
    if (!socket_->bind(QHostAddress::AnyIPv4, static_cast<quint16>(osc_port_))) {
        obs_log(LOG_WARNING, "spectra: OSC input port %d in use; OSC input disabled", osc_port_);
        socket_->deleteLater();
        socket_ = nullptr;
    } else {
        QObject::connect(socket_, &QUdpSocket::readyRead, this, &RealTriggerInput::on_osc_ready);
        obs_log(LOG_INFO, "spectra: OSC input on port %d", osc_port_);
    }

    // MIDI: open all ports now, then poll for hotplug.
    rescan_midi();
    rescan_ = new QTimer(this);
    rescan_->setInterval(1500);
    QObject::connect(rescan_, &QTimer::timeout, this, &RealTriggerInput::rescan_midi);
    rescan_->start();
}

void RealTriggerInput::stop() {
    if (rescan_) { rescan_->stop(); rescan_->deleteLater(); rescan_ = nullptr; }
    midi_.clear();          // closes each RtMidiIn
    midi_ports_open_ = 0;
    if (socket_) { socket_->close(); socket_->deleteLater(); socket_ = nullptr; }
}

void RealTriggerInput::on_osc_ready() {
    while (socket_ && socket_->hasPendingDatagrams()) {
        QByteArray buf;
        buf.resize(static_cast<int>(socket_->pendingDatagramSize()));
        QHostAddress from;
        socket_->readDatagram(buf.data(), buf.size(), &from);
        std::vector<std::byte> bytes;
        bytes.reserve(static_cast<std::size_t>(buf.size()));
        for (char c : buf) bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
        auto addr = osc_message::decode_address(bytes);
        if (!addr || !handler_) continue;
        InboundMessage m;
        m.source = spectra::TriggerSource{"osc", 0, 0, *addr};
        m.value = 0;
        m.from_loopback = from.isLoopback();
        handler_(m);
    }
}

void RealTriggerInput::midi_callback(double, std::vector<unsigned char>* msg, void* user) {
    auto* self = static_cast<RealTriggerInput*>(user);
    if (!msg || !self->handler_) return;
    if (auto m = parse_midi(*msg)) self->handler_(*m);   // posts to engine; thread-safe
}

void RealTriggerInput::rescan_midi() {
    // Probe count via a throwaway input; reopen all if it changed.
    try {
        RtMidiIn probe;
        unsigned int n = probe.getPortCount();
        if (n == midi_ports_open_) return;
        midi_.clear();
        for (unsigned int i = 0; i < n; ++i) {
            auto in = std::make_unique<RtMidiIn>();
            in->openPort(i);
            in->ignoreTypes(true, true, true);   // drop sysex/timing/sense
            in->setCallback(&RealTriggerInput::midi_callback, this);
            midi_.push_back(std::move(in));
        }
        midi_ports_open_ = n;
    } catch (const RtMidiError&) {
        // A device vanished mid-scan; try again next tick.
    }
}

}  // namespace spectra::host

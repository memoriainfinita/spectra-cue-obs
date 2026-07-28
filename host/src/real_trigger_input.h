// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: Qt + RtMidi.
#include <memory>
#include <vector>

#include <QObject>
#include <QUdpSocket>
#include <QTimer>

#include <spectra_host/trigger_input.h>

// RtMidi 6 declares its classes in rt::midi (with a global `using` in RtMidi.h).
namespace rt { namespace midi { class RtMidiIn; } }

namespace spectra::host {

// Opens a UDP socket (OSC) on the Qt thread and one RtMidiIn per MIDI input
// port, re-scanned on a timer for hotplug. Parsed messages go to the handler
// (which posts to the engine). Lives on the Qt main thread.
class RealTriggerInput : public QObject, public TriggerInput {
    Q_OBJECT
public:
    explicit RealTriggerInput(int osc_port, QObject* parent = nullptr);
    ~RealTriggerInput() override;
    void set_handler(Handler handler) override { handler_ = std::move(handler); }
    void start() override;
    void stop() override;

private:
    void on_osc_ready();
    void rescan_midi();
    static void midi_callback(double, std::vector<unsigned char>* msg, void* user);

    int osc_port_;
    Handler handler_;
    QUdpSocket* socket_{nullptr};
    QTimer* rescan_{nullptr};
    std::vector<std::unique_ptr<rt::midi::RtMidiIn>> midi_;
    unsigned int midi_ports_open_{0};
};

}  // namespace spectra::host

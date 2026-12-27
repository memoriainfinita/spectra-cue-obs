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
    void set_raw_midi_tap(RawMidiTap tap) override { raw_tap_ = std::move(tap); }
    void start() override;
    void stop() override;
    // False when the OSC port was already taken: a known port cannot fall back
    // to an ephemeral one, so the input stays down for the session.
    bool osc_active() const { return socket_ != nullptr; }
    int osc_port() const { return osc_port_; }

private:
    void on_osc_ready();
    void rescan_midi();
    void open_missing_midi();   // the listed ports with no input open yet
    static void midi_callback(double, std::vector<unsigned char>* msg, void* user);

    // What RtMidi is handed as its user pointer, so a callback knows which port
    // it came from.
    struct CallbackCtx {
        RealTriggerInput* self{nullptr};
        std::string port;
    };
    struct In {
        // Declared FIRST so it is destroyed LAST (members die in reverse order
        // of declaration): the RtMidiIn has to close, and stop calling back,
        // before the context its callback dereferences goes away. Heap, not a
        // value: RtMidi keeps the raw pointer, and the vector reallocating on
        // the next hotplug rescan would leave it dangling on a thread we do not
        // control.
        std::unique_ptr<CallbackCtx> ctx;
        std::unique_ptr<rt::midi::RtMidiIn> in;   // null if the port did not open
    };

    int osc_port_;
    Handler handler_;
    RawMidiTap raw_tap_;
    QUdpSocket* socket_{nullptr};
    QTimer* rescan_{nullptr};
    std::vector<In> midi_;   // one per listed port, in its order
    unsigned int midi_ports_open_{0};
    unsigned int midi_changes_seen_{0};
};

}  // namespace spectra::host

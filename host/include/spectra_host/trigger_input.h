// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>

#include <spectra_host/inbound_message.h>

namespace spectra::host {

// The only real-world seam for control input. The real impl opens QUdpSocket +
// RtMidi and calls the handler on the Qt / RtMidi thread; the fake injects.
class TriggerInput {
public:
    virtual ~TriggerInput() = default;
    using Handler = std::function<void(const InboundMessage&)>;
    virtual void set_handler(Handler handler) = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
};

}  // namespace spectra::host

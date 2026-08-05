// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/trigger_input.h>

namespace spectra::host {

struct FakeTriggerInput : TriggerInput {
    Handler handler;
    RawMidiTap raw_tap;
    void set_handler(Handler h) override { handler = std::move(h); }
    void set_raw_midi_tap(RawMidiTap t) override { raw_tap = std::move(t); }
    void start() override {}
    void stop() override {}
    void inject(const InboundMessage& m) { if (handler) handler(m); }
    void inject_raw(const std::string& port, const std::vector<std::byte>& bytes) {
        if (raw_tap) raw_tap(port, bytes);
    }
};

}  // namespace spectra::host

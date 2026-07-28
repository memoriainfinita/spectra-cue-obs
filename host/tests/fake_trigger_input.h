// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/trigger_input.h>

namespace spectra::host {

struct FakeTriggerInput : TriggerInput {
    Handler handler;
    void set_handler(Handler h) override { handler = std::move(h); }
    void start() override {}
    void stop() override {}
    void inject(const InboundMessage& m) { if (handler) handler(m); }
};

}  // namespace spectra::host

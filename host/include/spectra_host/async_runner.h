// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>

namespace spectra::host {

// Run this off the calling thread. Capability dispatch happens on the Qt thread
// (BridgeServer's request handling), so anything that reads a file or waits on
// an OS handle has to leave that thread or it freezes the whole interface for
// as long as it takes. The job owns everything it touches; nothing is handed
// back except through the capability's event sink, which is thread-safe by
// contract.
using Async = std::function<void(std::function<void()>)>;

}  // namespace spectra::host

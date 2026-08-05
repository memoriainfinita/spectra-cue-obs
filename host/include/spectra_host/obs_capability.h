// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/capability_registry.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Already built, and until now only reachable by firing a cue. Owns nothing:
// every method is one call through and back, so release stays the no-op.
//
// The setters answer "queued", not "done": the real backend hands them to the
// OBS UI thread with obs_queue_task(..., false), so ok:true means accepted.
// enumerate is the exception -- it runs inline, which is what the bridge
// already does for /api/obs_environment.
class ObsCapability : public Capability {
public:
    explicit ObsCapability(ObsBackend& backend) : obs_(backend) {}
    CapabilityResult call(const CapabilityCall& c) override;

private:
    ObsBackend& obs_;
};

}  // namespace spectra::host

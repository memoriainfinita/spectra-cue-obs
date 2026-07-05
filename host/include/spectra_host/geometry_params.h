// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

GeometryParams geometry_params_from_cue(const spectra::Cue& cue);

}  // namespace spectra::host

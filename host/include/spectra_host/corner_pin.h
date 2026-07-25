// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <array>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Row-major 3x3 mapping a DEST unit uv (filter output) back to the SOURCE unit
// uv, i.e. the inverse of the unit-square -> corner-quad map. The shader
// multiplies each output uv by this and samples the source at the
// perspective-divided result; results outside [0,1] are transparent.
std::array<float, 9> corner_pin_sample_matrix(const CornerPin& c);

bool corner_pin_is_identity(const CornerPin& c);

}  // namespace spectra::host

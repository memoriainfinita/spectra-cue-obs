// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

GeometryParams geometry_params_from_cue(const spectra::Cue& cue);

// Absolute canvas position for a visual cue. x/y are an offset (canvas pixels)
// from the anchor's reference point on the canvas: anchor `center` references
// the canvas center, so (0,0) centers the source (spec 2026-07-05: "posición
// centrada" default); `top_left` references (0,0); `bottom_right` references
// (w,h); etc. Pair with the same anchor as the scene-item alignment so the
// matching point of the source lands at this position.
struct CanvasPos { double x; double y; };
CanvasPos resolve_position(Anchor anchor, double x, double y,
                           double canvas_w, double canvas_h);

}  // namespace spectra::host

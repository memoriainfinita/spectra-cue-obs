// SPDX-License-Identifier: GPL-3.0
// Pure fade-curve math: no DOM, no Web Audio, node-testable. Mirror of
// core/src/curve.cpp (curve_value) plus the envelope polyline geometry.

// Maps normalized time t in [0,1] to normalized progress in [0,1]. `curve` is
// the snapshot object {shape, points} or a plain shape string (shorthand).
export function curveValue(curve, t) {
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  const shape = typeof curve === "string" ? curve : (curve && curve.shape) || "linear";
  switch (shape) {
    case "ease_in": return t * t;
    case "ease_out": return 1 - (1 - t) * (1 - t);
    case "s_curve": return t * t * (3 - 2 * t);          // smoothstep
    case "custom": {
      const pts = (curve && curve.points) || [];
      if (pts.length === 0) return t;
      if (t <= pts[0][0]) return pts[0][1];
      for (let i = 1; i < pts.length; i++) {
        if (t <= pts[i][0]) {
          const [t0, v0] = pts[i - 1], [t1, v1] = pts[i];
          if (t1 === t0) return v1;
          return v0 + ((t - t0) / (t1 - t0)) * (v1 - v0);
        }
      }
      return pts[pts.length - 1][1];
    }
    default: return t;                                    // linear + unknown
  }
}

// Envelope polyline over the playing window [inMs, outMs], on the file axis.
// g(ms) = min(fade-in gain, fade-out gain). y = height*(1-g): gain 0 sits at the
// bottom (silence = -inf), gain 1 at the top, like a DAW fade line.
export function envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                                 fileMs, width, height, viewStartMs = 0,
                                 viewSpanMs = fileMs, samples = 24 }) {
  const win = outMs - inMs;
  if (win <= 0) return [];
  const fi = Math.max(0, Math.min(fadeInMs || 0, win));
  const fo = Math.max(0, Math.min(fadeOutMs || 0, win));
  const xOf = (ms) => ((ms - viewStartMs) / viewSpanMs) * width;
  const gIn = (ms) => {
    if (fi <= 0 || ms >= inMs + fi) return 1;
    return curveValue(curveIn, (ms - inMs) / fi);
  };
  const gOut = (ms) => {
    if (fo <= 0 || ms <= outMs - fo) return 1;
    return 1 - curveValue(curveOut, (ms - (outMs - fo)) / fo);
  };
  const g = (ms) => Math.min(gIn(ms), gOut(ms));
  const times = new Set([inMs, outMs]);
  if (fi > 0) {
    times.add(inMs + fi);
    for (let i = 1; i < samples; i++) times.add(inMs + (fi * i) / samples);
  }
  if (fo > 0) {
    times.add(outMs - fo);
    for (let i = 1; i < samples; i++) times.add((outMs - fo) + (fo * i) / samples);
  }
  return [...times]
    .filter((ms) => ms >= inMs && ms <= outMs)
    .sort((a, b) => a - b)
    .map((ms) => [xOf(ms), height - g(ms) * height]);
}

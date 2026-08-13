// SPDX-License-Identifier: GPL-3.0
// Whether this panel is the one running on the machine that runs OBS.
//
// The host gates a handful of commands to loopback (bridge_routes.cpp:
// command_needs_loopback), so the panel has to know the same rule to disable
// what it cannot invoke instead of firing it and ignoring the 403. One
// definition, because two of them drifting is how Browse stayed a dead button
// after Open/Save/Save As were fixed.
export function isLocalHost(hostname) {
  return hostname === "127.0.0.1" || hostname === "localhost";
}

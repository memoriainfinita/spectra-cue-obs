// SPDX-License-Identifier: GPL-3.0
// The stylesheet is where a colour is defined. A canvas cannot take var(): the
// 2D context wants a resolved string, so a painter that hardcodes one ends up
// holding a copy that nobody updates. This reads the tokens back out of :root.
//
// Read once per paint rather than per stroke. That keeps it to one style read
// per frame and means a repaint after a token changes picks the new value up
// without anyone clearing anything.

export function theme(el = document.documentElement) {
  const s = getComputedStyle(el);
  return (name) => s.getPropertyValue(name).trim();
}

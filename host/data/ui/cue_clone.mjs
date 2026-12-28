// SPDX-License-Identifier: GPL-3.0
// Pure re-minting of a block of cues: new ids, batch numbering, and references
// resolved against the show it is landing in. No Preact, no DOM, no fetch.
//
// The block that comes in is never touched: everything works on a deep copy, so
// a failed paste cannot corrupt the clipboard or the snapshot it came from.

// The default bus is the reassignment target the whole project already uses
// (kMainBusId, core/include/spectra/show.h).
const DEFAULT_BUS = "main";

// Which descriptor kinds name what. Driven by the descriptor rather than a list
// of key names, the same way the inspector reads them, so a new cue-type does
// not need this file edited.
const DEST_KINDS = {
  osc_destination: "osc_destinations",
  midi_destination: "midi_destinations",
  http_destination: "http_destinations",
};

// getRandomValues, not randomUUID: randomUUID is secure-context only and the
// LAN panel is served over plain HTTP, where it does not exist. This is the
// same call api.js already uses for the client id, which is proven on the LAN.
export function makeIdMinter() {
  const seed = Array.from(crypto.getRandomValues(new Uint8Array(8)),
                          (b) => b.toString(16).padStart(2, "0")).join("");
  let n = 0;
  return () => "cue-" + seed + "-" + (++n).toString(16);
}

// Mirror of child_suffix (core/src/cue_number.cpp): suffixes count 1..9, 11..19,
// 21.., so no suffix ends in '0', and they are padded to the width the sibling
// count needs. Kept in step with the core by cue_clone.test.mjs, which pins the
// exact strings.
export function childSuffix(k, n) {
  const value = Math.floor((k - 1) / 9) * 10 + ((k - 1) % 9) + 1;
  let width = 1, capacity = 9;
  while (capacity < n) { width += 1; capacity *= 10; }
  return String(value).padStart(width, "0");
}

export function maxCueNumber(show) {
  let max = 0;
  const walk = (cues) => (cues || []).forEach((c) => {
    const n = parseInt(String(c.number || "0"), 10);
    if (Number.isFinite(n) && n > max) max = n;
    walk(c.children);
  });
  ((show && show.lists) || []).forEach((l) => walk(l.cues));
  // Numbers are unique across the whole show, and an Action Button owns its cue
  // outright: it belongs to the show without being in any list. The core counts
  // it (Show::for_each_cue), so a number minted without it lands on one the
  // bridge already holds and add_cues rejects the paste.
  ((show && show.button_sets) || []).forEach((s) =>
    (s.layout || []).forEach((slot) => { if (slot.cue) walk([slot.cue]); }));
  return max;
}

function propsOf(cue, descriptors) {
  const d = descriptors && descriptors[cue.type];
  return (d && d.properties) || [];
}

// The names the block's referenced ids stand for, captured while the source
// show is still in hand. A cue stores only ids, and the name is the only thing
// that means anything in another show.
export function collectRefNames(cues, show, descriptors) {
  const out = {};
  const nameIn = (list, id) => {
    const hit = (list || []).find((x) => x.id === id);
    return hit ? hit.name : null;
  };
  const walk = (list) => (list || []).forEach((cue) => {
    const params = cue.params || {};
    for (const p of propsOf(cue, descriptors)) {
      if (p.kind === "sends") {
        for (const s of params[p.key] || []) {
          const n = nameIn(show.buses, s.bus);
          if (n != null) out[s.bus] = n;
        }
      } else if (DEST_KINDS[p.kind]) {
        const id = params[p.key];
        const n = id ? nameIn(show[DEST_KINDS[p.kind]], id) : null;
        if (n != null) out[id] = n;
      }
    }
    walk(cue.children);
  });
  walk(cues);
  return out;
}

// id -> name -> nothing, the one rule for every bus and destination.
// Returns the id to use, or null when nothing could be found.
function resolveRef(id, list, refNames) {
  if (!id) return null;
  const byId = (list || []).find((x) => x.id === id);
  if (byId) return byId.id;
  const wanted = refNames && refNames[id];
  if (wanted) {
    const byName = (list || []).find((x) => x.name === wanted);
    if (byName) return byName.id;
  }
  return null;
}

export function cloneBlock(cues, { newId, startNumber, show, descriptors, refNames } = {}) {
  const copy = JSON.parse(JSON.stringify(cues || []));
  const idMap = {};
  const notes = [];
  let next = startNumber;

  // Pass one: ids and numbers. Children are numbered off their new parent, or
  // pasting a group beside the original repeats its children's numbers and the
  // show ends up with two cues sharing one.
  const mintTree = (cue, number) => {
    idMap[cue.id] = newId();
    cue.id = idMap[cue.id];
    cue.number = number;
    const kids = cue.children || [];
    kids.forEach((ch, i) => {
      const base = number.indexOf(".") === -1 ? number + "." : number;
      mintTree(ch, base + childSuffix(i + 1, kids.length));
    });
  };
  copy.forEach((cue) => mintTree(cue, String(next++)));

  // Pass two: references, with the map complete -- a reference can point at a
  // cue further down the block than the one carrying it.
  const fixTree = (cue) => {
    const params = cue.params || {};
    for (const p of propsOf(cue, descriptors)) {
      if (p.kind === "cue") {
        // Cues are matched by id only. Cue names are not unique, and hitting
        // the wrong one by coincidence is worse than reading as broken.
        if (!cue.target) continue;
        if (idMap[cue.target]) { cue.target = idMap[cue.target]; continue; }
        const stillThere = findCueById(show, cue.target);
        if (!stillThere) { notes.push({ kind: "cue", id: cue.target }); cue.target = ""; }
      } else if (p.kind === "sends") {
        for (const s of params[p.key] || []) {
          const hit = resolveRef(s.bus, show.buses, refNames);
          if (hit) { s.bus = hit; continue; }
          notes.push({ kind: "bus", id: s.bus });
          s.bus = DEFAULT_BUS;   // sounding on the wrong bus is visible and harmless
        }
      } else if (DEST_KINDS[p.kind]) {
        const id = params[p.key];
        if (!id) continue;
        const hit = resolveRef(id, show[DEST_KINDS[p.kind]], refNames);
        if (hit) { params[p.key] = hit; continue; }
        // Emptied, not kept: a dead id still passes the cue-type's validate,
        // which only checks the field is non-empty, so the cue would never read
        // as broken. Empty cannot reach the wrong device either.
        params[p.key] = "";
        notes.push({ kind: "destination", id });
      }
    }
    (cue.children || []).forEach(fixTree);
  };
  copy.forEach(fixTree);

  return { cues: copy, idMap, notes };
}

function findCueById(show, id) {
  let hit = null;
  const walk = (cues) => (cues || []).forEach((c) => {
    if (c.id === id) hit = c;
    if (!hit) walk(c.children);
  });
  ((show && show.lists) || []).forEach((l) => { if (!hit) walk(l.cues); });
  // A cue owned by an Action Button is in no list, and it can be a target too.
  ((show && show.button_sets) || []).forEach((s) =>
    (s.layout || []).forEach((slot) => { if (slot.cue && !hit) walk([slot.cue]); }));
  return hit;
}

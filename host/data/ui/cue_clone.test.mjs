// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { childSuffix, maxCueNumber, cloneBlock,
         collectRefNames, makeIdMinter } from "./cue_clone.mjs";

// A deterministic minter: the ids only have to be new and stable for the test.
const minter = () => { let n = 0; return () => "new-" + (++n); };

const DESCRIPTORS = {
  control: { properties: [{ key: "target_cue", kind: "cue" }] },
  audio: { properties: [{ key: "sends", kind: "sends" }] },
  osc: { properties: [{ key: "destination", kind: "osc_destination" }] },
};

const SHOW = {
  buses: [{ id: "main", name: "Main" }, { id: "fx", name: "FX" }],
  osc_destinations: [{ id: "d1", name: "Lights" }],
  lists: [{ id: "L", cues: [
    { id: "c1", number: "1", type: "audio", children: [] },
    { id: "c9", number: "9", type: "audio", children: [] },
  ] }],
};

test("child suffixes match the numbering the core produces", () => {
  assert.equal(childSuffix(1, 2), "1");
  assert.equal(childSuffix(9, 9), "9");
  assert.equal(childSuffix(10, 12), "11");
  assert.equal(childSuffix(1, 12), "01");
});

test("the batch starts after the highest number in the show", () => {
  assert.equal(maxCueNumber(SHOW), 9);
});

// An Action Button owns its cue outright: it is in the show but in no list, and
// the core counts it (Show::for_each_cue). Missing it here mints a number the
// bridge already considers taken, and add_cues rejects every paste.
test("an Action Button's owned cue counts toward the highest number", () => {
  const show = {
    lists: [{ id: "L", cues: [{ id: "c4", number: "4", type: "audio", children: [] }] }],
    button_sets: [{ id: "S", layout: [
      { page: 0, row: 0, col: 0, key: "q",
        cue: { id: "owned", number: "5", type: "audio", children: [] } },
      { page: 0, row: 0, col: 1, key: "w", cue_ref: "c4" },
    ] }],
  };
  assert.equal(maxCueNumber(show), 5);
});

test("an owned cue's own children count too", () => {
  const show = {
    lists: [{ id: "L", cues: [{ id: "c1", number: "1", type: "audio", children: [] }] }],
    button_sets: [{ id: "S", layout: [
      { cue: { id: "g", number: "6", type: "group", children: [
        { id: "g1", number: "7", type: "audio", children: [] },
      ] } },
    ] }],
  };
  assert.equal(maxCueNumber(show), 7);
});

test("every cue in the block gets a fresh id including children", () => {
  const block = [{ id: "g", number: "3", type: "group", group_mode: "timeline",
                   children: [{ id: "g1", number: "3.1", type: "audio", children: [] }] }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].id, "new-1");
  assert.equal(out.cues[0].children[0].id, "new-2");
  assert.notEqual(out.cues[0].children[0].id, "g1");
});

test("numbers are minted for the batch and children hang off the new parent", () => {
  const block = [
    { id: "g", number: "3", type: "group", group_mode: "timeline",
      children: [{ id: "g1", number: "3.1", type: "audio", children: [] },
                 { id: "g2", number: "3.2", type: "audio", children: [] }] },
    { id: "x", number: "4", type: "audio", children: [] },
  ];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].number, "10");
  // Children renumber off the new parent, or pasting beside the original
  // repeats 3.1 and 3.2 and the show has two cues with one number.
  assert.deepEqual(out.cues[0].children.map((c) => c.number), ["10.1", "10.2"]);
  assert.equal(out.cues[1].number, "11");
});

test("a reference inside the block follows the copy", () => {
  const block = [
    { id: "a", number: "1", type: "audio", children: [] },
    { id: "b", number: "2", type: "control", target: "a", children: [] },
  ];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[1].target, out.cues[0].id);
  assert.notEqual(out.cues[1].target, "a");
});

test("a reference outside the block is kept when it still exists", () => {
  const block = [{ id: "b", number: "2", type: "control", target: "c1", children: [] }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].target, "c1");
  assert.deepEqual(out.notes, []);
});

test("a target that no longer exists is cleared so the cue reads as broken", () => {
  const block = [{ id: "b", number: "2", type: "control", target: "ghost", children: [] }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].target, "");
  assert.deepEqual(out.notes, [{ kind: "cue", id: "ghost" }]);
});

test("a target owned by an Action Button is kept", () => {
  const withButton = { ...SHOW, button_sets: [{ id: "s", layout: [
    { cue: { id: "btn", number: "9", type: "group",
             children: [{ id: "btn-kid", number: "9.1", type: "audio", children: [] }] } }] }] };
  const block = ["btn", "btn-kid"].map((target, i) =>
    ({ id: "b" + i, number: "2", type: "control", target, children: [] }));
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: withButton,
                                  descriptors: DESCRIPTORS });
  assert.deepEqual(out.cues.map((c) => c.target), ["btn", "btn-kid"]);
  assert.deepEqual(out.notes, []);
});

test("a bus that is gone falls back to the default bus", () => {
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "ghost", level: 1 }, { bus: "fx", level: 0.5 }] } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.deepEqual(out.cues[0].params.sends.map((s) => s.bus), ["main", "fx"]);
  assert.equal(out.notes.length, 1);
});

test("a destination that is gone is emptied rather than left pointing nowhere", () => {
  // Emptied, not kept: an id that names nothing still passes the cue-type's
  // validate (it only checks non-empty), so the cue would never read as broken.
  const block = [{ id: "o", number: "2", type: "osc", children: [],
                   params: { destination: "ghost", address: "/go" } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].params.destination, "");
  assert.equal(out.notes.length, 1);
});

test("a destination that is still there is kept", () => {
  const block = [{ id: "o", number: "2", type: "osc", children: [],
                   params: { destination: "d1", address: "/go" } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].params.destination, "d1");
});

test("a bus that is gone is matched by name in the new show", () => {
  // The point of the name step: pasting into another show, where the bus the
  // block used exists under a different id.
  const other = { buses: [{ id: "bus-77", name: "FX" }, { id: "main", name: "Main" }],
                  osc_destinations: [], lists: [{ id: "L", cues: [] }] };
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "fx", level: 0.5 }] } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: other,
                                  descriptors: DESCRIPTORS, refNames: { fx: "FX" } });
  assert.equal(out.cues[0].params.sends[0].bus, "bus-77");
  assert.deepEqual(out.notes, []);
});

test("a destination is matched by name too", () => {
  const other = { buses: [{ id: "main", name: "Main" }],
                  osc_destinations: [{ id: "zz", name: "Lights" }],
                  lists: [{ id: "L", cues: [] }] };
  const block = [{ id: "o", number: "2", type: "osc", children: [],
                   params: { destination: "d1", address: "/go" } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: other,
                                  descriptors: DESCRIPTORS, refNames: { d1: "Lights" } });
  assert.equal(out.cues[0].params.destination, "zz");
});

test("collectRefNames records the names the ids stand for", () => {
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "fx", level: 1 }] } }];
  assert.deepEqual(collectRefNames(block, SHOW, DESCRIPTORS), { fx: "FX" });
});

test("the minter makes distinct ids shaped like the core's", () => {
  // Exercised for real: the tests above inject newId, and this is the one line
  // that would fail on the LAN panel if it ever reached for randomUUID.
  const mint = makeIdMinter();
  const a = mint(), b = mint();
  assert.notEqual(a, b);
  assert.match(a, /^cue-[0-9a-f]{16}-[0-9a-f]+$/);
});

test("the source block is not modified", () => {
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "main", level: 1 }] } }];
  const before = JSON.stringify(block);
  cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW, descriptors: DESCRIPTORS });
  assert.equal(JSON.stringify(block), before);
});

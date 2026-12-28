// SPDX-License-Identifier: GPL-3.0
import { formatSource, noteName, emptySource } from "./trigger_source.mjs";
import assert from "node:assert";

// noteName: MIDI 60 = C3 (Yamaha convention: 60 -> C3)
assert.equal(noteName(60), "C3");
assert.equal(noteName(61), "C#3");

assert.equal(formatSource({ kind: "midi_note", channel: 1, number: 60 }), "Note C3 · ch 1");
assert.equal(formatSource({ kind: "midi_cc", channel: 2, number: 7 }), "CC 7 · ch 2");
assert.equal(formatSource({ kind: "midi_pc", channel: 1, number: 5 }), "Program 5 · ch 1");
assert.equal(formatSource({ kind: "osc", address: "/spectra/go" }), "OSC /spectra/go");
assert.equal(formatSource(null), "—");

assert.deepEqual(emptySource("osc"), { kind: "osc", channel: 0, number: 0, address: "" });

// The host reports channels 1-16 and matches them exactly: 0 would never fire.
for (const kind of ["midi_note", "midi_cc", "midi_pc"])
  assert.equal(emptySource(kind).channel, 1);

const ES = { src_note: "Nota", src_program: "Programa", ch_short: "canal" };
assert.equal(formatSource({ kind: "midi_note", channel: 1, number: 60 }, ES), "Nota C3 · canal 1");
assert.equal(formatSource({ kind: "midi_pc", channel: 2, number: 5 }, ES), "Programa 5 · canal 2");

console.log("trigger_source.test.mjs OK");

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

console.log("trigger_source.test.mjs OK");

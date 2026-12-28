// SPDX-License-Identifier: GPL-3.0
import assert from "node:assert";
import { TYPES, parseMessages, addMessage, removeMessage, setField } from "./midi_messages.mjs";

assert.deepStrictEqual(TYPES, ["note_on", "note_off", "cc", "program_change"]);
assert.deepStrictEqual(parseMessages(null), []);
let m = addMessage([]);
assert.strictEqual(m.length, 1);
assert.strictEqual(m[0].type, "note_on");
m = setField(m, 0, "number", 60);
assert.strictEqual(m[0].number, 60);
m = setField(m, 0, "type", "cc");
assert.strictEqual(m[0].type, "cc");
m = removeMessage(m, 0);
assert.strictEqual(m.length, 0);
console.log("midi_messages.mjs OK");

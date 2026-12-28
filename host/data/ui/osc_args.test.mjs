// SPDX-License-Identifier: GPL-3.0
import assert from "node:assert";
import { parseArgs, addArg, removeArg, setType, setValue, TYPES } from "./osc_args.mjs";

assert.deepEqual(parseArgs(null), []);
assert.deepEqual(parseArgs([{ type: "i", value: 3 }]), [{ type: "i", value: 3 }]);

let a = addArg([]);
assert.equal(a.length, 1);
assert.equal(a[0].type, "f");

a = setValue(a, 0, 2.5);
assert.equal(a[0].value, 2.5);

a = setType(a, 0, "s");
assert.equal(a[0].type, "s");
assert.equal(a[0].value, "");        // sane default for string

a = setType(a, 0, "T");
assert.equal(a[0].type, "T");
assert.equal(a[0].value, undefined); // T/F carry no value

a = addArg(a);
assert.equal(a.length, 2);
a = removeArg(a, 0);
assert.equal(a.length, 1);

assert.deepEqual(TYPES, ["i", "f", "s", "T", "F"]);
console.log("osc_args ok");

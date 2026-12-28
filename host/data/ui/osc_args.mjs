// SPDX-License-Identifier: GPL-3.0
// Pure logic for the OSC arguments editor. No DOM. Mirrors the sends editor's
// immutable-array style: every op returns a new array.
export const TYPES = ["i", "f", "s", "T", "F"];

export function parseArgs(value) {
  return Array.isArray(value) ? value : [];
}

function defaultValue(type) {
  if (type === "s") return "";
  if (type === "T" || type === "F") return undefined;
  return 0; // i, f
}

export function addArg(args) {
  return [...args, { type: "f", value: 0 }];
}

export function removeArg(args, i) {
  return args.filter((_, k) => k !== i);
}

export function setType(args, i, type) {
  return args.map((a, k) => {
    if (k !== i) return a;
    const v = defaultValue(type);
    return v === undefined ? { type } : { type, value: v };
  });
}

export function setValue(args, i, value) {
  return args.map((a, k) => (k === i ? { ...a, value } : a));
}

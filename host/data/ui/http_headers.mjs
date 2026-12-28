// SPDX-License-Identifier: GPL-3.0
// Pure logic for the HTTP headers editor. No DOM. Mold: osc_args.mjs — every op
// returns a new array.
export function parseHeaders(value) {
  return Array.isArray(value) ? value : [];
}

export function addHeader(headers) {
  return [...headers, { name: "", value: "" }];
}

export function removeHeader(headers, i) {
  return headers.filter((_, k) => k !== i);
}

export function setName(headers, i, name) {
  return headers.map((h, k) => (k === i ? { ...h, name } : h));
}

export function setValue(headers, i, value) {
  return headers.map((h, k) => (k === i ? { ...h, value } : h));
}

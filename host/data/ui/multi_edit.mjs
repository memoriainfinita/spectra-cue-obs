// SPDX-License-Identifier: GPL-3.0
// Pure multi-edit model: no Preact, no DOM, no knowledge of the panel state.
// The caller passes the cue objects it already holds; this file only decides
// what a set of cues agrees on and what the plural command body looks like.

export const MIXED = Symbol("mixed");

export function isMixed(v) { return v === MIXED; }

// Equality by serialisation: fades, sends and osc args are plain objects and
// arrays, and two equal ones must read as agreeing. undefined serialises to
// undefined, so a cue without the field never matches a cue with it.
function same(a, b) { return JSON.stringify(a) === JSON.stringify(b); }

export function commonValue(values) {
  if (values.length === 0) return undefined;
  const first = values[0];
  return values.every((v) => same(v, first)) ? first : MIXED;
}

export function commonOf(cues, get) {
  return commonValue(cues.map(get));
}

export function commonParam(cues, key) {
  return commonOf(cues, (c) => (c.params || {})[key]);
}

export function homogeneousType(cues) {
  if (cues.length === 0) return null;
  const t = cues[0].type;
  return cues.every((c) => c.type === t) ? t : null;
}

// The body of edit_cues. Sections it was not given are omitted rather than sent
// empty: the host reads "contains" to decide whether params is being touched at
// all, and an empty params_patch would still be a params edit for that check.
export function editBody(ids, { patch, unset, paramsPatch, paramsUnset } = {}) {
  const body = { cue_ids: ids };
  if (patch && Object.keys(patch).length) body.patch = patch;
  if (unset && unset.length) body.unset = unset;
  if (paramsPatch && Object.keys(paramsPatch).length) body.params_patch = paramsPatch;
  if (paramsUnset && paramsUnset.length) body.params_unset = paramsUnset;
  return body;
}

// The properties a mixed selection may edit: a key counts as shared only when
// every selected type declares it with the same kind and the same constraints.
// Equal constraints is what keeps `file` out of an audio+video selection, where
// the filters differ and one picker would feed both types the same media.
// A type the snapshot carries no descriptor for (group, an absent plugin) has
// unknown params, so it shares nothing.
export function commonProperties(descriptors, types) {
  if (!types || types.length === 0) return [];
  const descs = types.map((t) => (descriptors || {})[t]);
  if (descs.some((d) => !d || !d.properties)) return [];
  return descs[0].properties.filter((p) => descs.every(
    (d) => d.properties.some((q) => q.key === p.key && q.kind === p.kind
                                    && same(q.extra, p.extra))));
}

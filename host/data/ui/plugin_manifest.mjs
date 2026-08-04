// SPDX-License-Identifier: GPL-3.0
// What the panel needs from an /api/plugins entry. Pure: no fetch, no import.
//
// Validating the manifest itself is the host's job and only the host's: it
// already refused an unsupported api version, an id that does not match its
// folder and an entrypoint that could leave the folder, and it says why in
// `error`. What is checked here is the shape of the entry the panel is about to
// build a URL out of.

const nonEmptyString = (v) => typeof v === "string" && v.length > 0;

// "" when usable; otherwise a reason naming the field.
export function pluginEntryProblem(entry) {
  if (!entry || typeof entry !== "object") return "plugin entry is not an object";
  for (const key of ["id", "entrypoint"])
    if (!nonEmptyString(entry[key])) return "missing or non-string field: " + key;
  return "";
}

// Sorted by id: activation order must not depend on the order the host walked
// the directory in.
export function activatablePlugins(list) {
  if (!Array.isArray(list)) return [];
  return list
    .filter((e) => !pluginEntryProblem(e) && e.loadable === true && e.enabled === true)
    .sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
}

// The difference between what is running and what should be. Returned as two
// lists rather than applied here so the arithmetic is testable without a
// browser, and so calling it twice in a row is a no-op: the panel that pressed
// the switch also receives the plugins_changed it caused.
export function pluginsToSync(entries, activeIds, safeMode) {
  const active = Array.isArray(activeIds) ? activeIds : [];
  const want = safeMode ? [] : activatablePlugins(entries).map((e) => e.id);
  return {
    activate: want.filter((id) => !active.includes(id)),
    deactivate: active.filter((id) => !want.includes(id)),
  };
}

// `revision` rises on every reload. Without a changing URL, import() hands back
// the cached module and the CEF hands back the cached bytes, so editing a
// plugin would need an OBS restart to be seen.
export function entrypointUrl(entry, revision) {
  const version = typeof entry.version === "string" ? entry.version : "0";
  return "/plugins/" + entry.id + "/" + entry.entrypoint +
         "?v=" + encodeURIComponent(version) + "-" + revision;
}

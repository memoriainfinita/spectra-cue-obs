// SPDX-License-Identifier: GPL-3.0
// Language selection and the labels that do not come straight from strings.json:
// what the C++ cue types and the undo stack describe in English. Pure: no DOM.

// English is the base every other language is merged over, so it is not listed.
export const LANGUAGES = ["es"];

// "es-ES" -> "es"; anything without a translation (or an unreplaced
// placeholder) -> "en".
export function pickLanguage(locale) {
  const lang = String(locale || "").toLowerCase().split(/[-_]/)[0];
  return LANGUAGES.includes(lang) ? lang : "en";
}

// A key the translation lacks keeps its English text instead of going blank.
export function mergeStrings(base, translated) {
  const out = { ...base };
  for (const [k, v] of Object.entries(translated || {}))
    if (typeof v === "string" && v !== "") out[k] = v;
  return out;
}

export const fill = (text, values) =>
  String(text || "").replace(/\{(\w+)\}/g, (m, k) => (k in values ? String(values[k]) : m));

export const typeLabel = (S, type) => S["type_" + type] || type;

// A property's English label lives in its cue type's descriptor; a translation
// may name it by key, or by type and key when two types mean different things.
export const propLabel = (S, type, prop) =>
  S["prop_" + type + "_" + prop.key] || S["prop_" + prop.key] || prop.label;

export function enumLabel(S, value) {
  if (value === "") return S.enum_auto || "";
  return S["enum_" + value] || value;
}

// The undo stack hands over finished English sentences (core/commands.h). These
// are their shapes; {x} is the part that varies.
const UNDO = [
  ["undo_add_cues", /^Add (\d+) cues$/], ["undo_edit_cues", /^Edit (\d+) cues$/],
  ["undo_remove_cues", /^Remove (\d+) cues$/], ["undo_move_cues", /^Move (\d+) cues$/],
  ["undo_color_cues", /^Color (\d+) cues$/],
  ["undo_add_cue", /^Add cue (.*)$/], ["undo_edit_cue", /^Edit cue (.*)$/],
  ["undo_remove_cue", /^Remove cue$/], ["undo_move_cue", /^Move cue$/],
  ["undo_color_cue", /^Color cue$/], ["undo_renumber", /^Renumber list$/],
  ["undo_button_grid", /^Set button grid$/], ["undo_button", /^(?:Edit buttons|(?:Assign|Create|Remove|Move) button|Set button key)$/],
  ["undo_add_destination", /^Add (?:OSC|HTTP|MIDI) destination (.*)$/],
  ["undo_edit_destination", /^Edit (?:OSC|HTTP|MIDI) destination (.*)$/],
  ["undo_remove_destination", /^Remove (?:OSC|HTTP|MIDI) destination$/],
  ["undo_add_bus", /^Add bus (.*)$/], ["undo_edit_bus", /^Edit bus (.*)$/],
  ["undo_remove_bus", /^Remove bus$/],
  ["undo_add_trigger", /^Add trigger$/], ["undo_edit_trigger", /^Edit trigger$/],
  ["undo_remove_trigger", /^Remove trigger$/],
  ["undo_add_feedback", /^Add feedback$/], ["undo_edit_feedback", /^Edit feedback$/],
  ["undo_remove_feedback", /^Remove feedback$/],
  ["undo_add_list", /^Add list (.*)$/], ["undo_rename_list", /^Rename list (.*)$/],
  ["undo_reorder_lists", /^Reorder lists$/], ["undo_remove_list", /^Remove list$/],
  ["undo_add_set", /^Add set (.*)$/], ["undo_rename_set", /^Rename set (.*)$/],
  ["undo_reorder_sets", /^Reorder sets$/], ["undo_remove_set", /^Remove set$/],
];
export const UNDO_KEYS = UNDO.map(([k]) => k);

export function undoLabel(S, label) {
  for (const [key, re] of UNDO) {
    const m = re.exec(label || "");
    if (m) return S[key] ? fill(S[key], { x: m[1] || "" }) : label;
  }
  return label || "";
}

// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { LANGUAGES, UNDO_KEYS, pickLanguage, mergeStrings, fill, typeLabel, propLabel,
         enumLabel, undoLabel } from "./i18n.mjs";

const read = (name) => readFileSync(new URL(name, import.meta.url), "utf8");
const en = JSON.parse(read("./strings.json"));
const holes = (s) => (s.match(/\{\w+\}/g) || []).sort();

test("the OBS locale picks the language, English when there is none", () => {
  assert.equal(pickLanguage("es-ES"), "es");
  assert.equal(pickLanguage("ES_mx"), "es");
  assert.equal(pickLanguage("en-US"), "en");
  assert.equal(pickLanguage("de-DE"), "en");
  assert.equal(pickLanguage("__SPECTRA_LOCALE__"), "en");
  assert.equal(pickLanguage(undefined), "en");
});

test("a missing or empty translation keeps the English text", () => {
  assert.deepEqual(mergeStrings({ a: "A", b: "B", c: "C" }, { a: "x", b: "" }),
                   { a: "x", b: "B", c: "C" });
});

for (const lang of LANGUAGES) {
  const tr = JSON.parse(read(`./strings.${lang}.json`));
  test(`${lang}: every English text is translated, with the same placeholders`, () => {
    for (const [k, v] of Object.entries(en)) {
      assert.ok(tr[k], `${lang} lacks ${k}`);
      assert.deepEqual(holes(tr[k]), holes(v), `placeholders of ${k}`);
    }
  });
  test(`${lang}: extra keys are only the ones English takes from the host`, () => {
    for (const k of Object.keys(tr))
      if (!(k in en)) assert.ok(k.startsWith("prop_") || UNDO_KEYS.includes(k), `stray ${k}`);
    for (const k of UNDO_KEYS) assert.ok(tr[k], `${lang} lacks ${k}`);
  });
}

test("every text a panel names literally exists", () => {
  const files = readdirSync(new URL(".", import.meta.url))
    .filter((f) => /\.m?js$/.test(f) && !f.endsWith(".test.mjs") && f !== "i18n.mjs");
  assert.ok(files.length > 40);
  let seen = 0;
  for (const f of files)
    for (const [, k] of read("./" + f).matchAll(/(?<![\w.])S\.([a-z]\w*)/g)) {
      seen++;
      assert.ok(k in en, `${f} uses S.${k}`);
    }
  assert.ok(seen > 200);
});

test("descriptor labels: by type and key, by key, else the host's own", () => {
  const S = { prop_audio_file: "Archivo de audio", prop_volume: "Volumen" };
  assert.equal(propLabel(S, "audio", { key: "file", label: "Audio file" }), "Archivo de audio");
  assert.equal(propLabel(S, "audio", { key: "volume", label: "Volume" }), "Volumen");
  assert.equal(propLabel(S, "laser", { key: "beam", label: "Beam" }), "Beam");
});

test("unknown types and enum values show as they are", () => {
  assert.equal(typeLabel(en, "audio"), "Audio");
  assert.equal(typeLabel(en, "laser"), "laser");
  assert.equal(enumLabel(en, "set_scene"), "Switch scene");
  assert.equal(enumLabel(en, "GET"), "GET");
  assert.equal(enumLabel(en, ""), "Automatic");
});

test("undo labels are translated by shape and stay English without a translation", () => {
  const es = JSON.parse(read("./strings.es.json"));
  assert.equal(undoLabel(es, "Edit cue 3.5"), "Editar cue 3.5");
  assert.equal(undoLabel(es, "Edit 12 cues"), "Editar 12 cues");
  assert.equal(undoLabel(es, "Add MIDI destination Desk"), "Añadir destino Desk");
  assert.equal(undoLabel(es, "Rename list button wall"), "Renombrar lista button wall");
  assert.equal(undoLabel(es, "Set button key"), "Editar botón");
  assert.equal(undoLabel(en, "Edit cue 3.5"), "Edit cue 3.5");
  assert.equal(undoLabel(es, "Something new"), "Something new");
  assert.equal(undoLabel(es, ""), "");
});

test("every undo label core can produce has a shape", () => {
  const src = read("../../../core/include/spectra/commands.h");
  const es = JSON.parse(read("./strings.es.json"));
  const labels = [...src.matchAll(/"((?:Add|Edit|Remove|Move|Color|Set|Rename|Reorder|Renumber)\b[^"]*)"/g)]
    .map((m) => m[1]);
  assert.ok(labels.length > 30);
  for (const l of labels) {
    // A trailing space means the name, or the count, is appended in C++.
    const text = /^\w+ $/.test(l) ? l + "3 cues" : l.endsWith(" ") ? l + "X" : l;
    assert.notEqual(undoLabel(es, text), text, `no shape for "${text}"`);
  }
});

test("fill leaves an unknown placeholder alone", () => {
  assert.equal(fill("{n} of {m}", { n: 2 }), "2 of {m}");
});

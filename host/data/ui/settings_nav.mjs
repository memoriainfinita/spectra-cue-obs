// SPDX-License-Identifier: GPL-3.0
// Model of the settings dialog navigation. Pure so the split between what the
// show carries and what the installation carries is testable and explicit.
//
// The split is not cosmetic: "show" sections are saved inside the .spectra file,
// "application" sections live in AppSettings and belong to this installation.
// Mixing them unlabelled produces the classic "I saved the show, why was the
// port not saved?".

export const SETTINGS_SECTIONS = [
  { id: "buses", block: "show", stringKey: "tab_buses" },
  { id: "osc", block: "show", stringKey: "tab_osc" },
  { id: "http", block: "show", stringKey: "tab_http" },
  { id: "midi", block: "show", stringKey: "tab_midi" },
  { id: "feedback", block: "show", stringKey: "tab_feedback" },
  { id: "control", block: "show", stringKey: "tab_control" },
  { id: "network", block: "application", stringKey: "network" },
];

const BLOCK_ORDER = ["show", "application"];

export function settingsBlocks() {
  return BLOCK_ORDER.map((block) => ({
    block,
    sections: SETTINGS_SECTIONS.filter((s) => s.block === block),
  }));
}

export function resolveSettingsSection(chosen) {
  return SETTINGS_SECTIONS.some((s) => s.id === chosen) ? chosen : SETTINGS_SECTIONS[0].id;
}

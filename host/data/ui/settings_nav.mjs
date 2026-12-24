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
  { id: "general", block: "application", stringKey: "settings_general" },
  { id: "network", block: "application", stringKey: "network" },
  { id: "plugins", block: "application", stringKey: "tab_plugins" },
];

// Plugin sections do not join the two blocks above: those are split by where
// they persist (the show file vs this installation), and a third party's screen
// is neither. It is also the only block whose contents come and go while the
// app is running.
const BLOCK_ORDER = ["show", "application"];

export function settingsBlocks(pluginSections) {
  const extra = Array.isArray(pluginSections) ? pluginSections : [];
  const blocks = BLOCK_ORDER.map((block) => ({
    block,
    sections: SETTINGS_SECTIONS.filter((s) => s.block === block),
  }));
  if (extra.length)
    blocks.push({ block: "plugins",
                  sections: extra.map((s) => ({ ...s, block: "plugins" })) });
  return blocks;
}

export function resolveSettingsSection(chosen, pluginSections) {
  const extra = Array.isArray(pluginSections) ? pluginSections : [];
  const known = SETTINGS_SECTIONS.some((s) => s.id === chosen) ||
                extra.some((s) => s.id === chosen);
  return known ? chosen : SETTINGS_SECTIONS[0].id;
}

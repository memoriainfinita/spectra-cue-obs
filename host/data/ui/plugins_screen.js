// SPDX-License-Identifier: GPL-3.0
// The plugins screen: what is installed, what is running, and the switch.
//
// Plugins that failed to load are listed too, with the reason the host gave.
// Hiding them would turn a broken manifest into a plugin that silently does not
// exist, which is the hardest thing to debug from the outside.
//
// Stateless: the lifecycle functions in app.js refresh the list and repaint, so
// a copy of any of this here would be a second truth to keep in step.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

function PluginRow({ entry, active, isLocal, onToggle, onReload }) {
  // Enabling something that cannot load would persist an id that is never going
  // to run; reloading only means anything for what is currently running. The
  // whole row is dead off loopback, because the host refuses those
  // three commands off loopback and a switch that answers 403 in silence is
  // worse than one that is visibly off.
  const canToggle = isLocal && entry.loadable;
  // The switch follows what is enabled, not what is running. The two differ
  // exactly when it matters: in safe mode, and for a plugin that threw in
  // activate, nothing runs and the switch has to be able to turn it off.
  const on = !!entry.enabled;
  const canReload = isLocal && active;
  return html`<div class=${"plug-row" + (entry.loadable ? "" : " broken")}>
    <div class="plug-head">
      <span class="plug-name">${entry.name || entry.id}</span>
      ${entry.version ? html`<span class="plug-version">${entry.version}</span>` : null}
      ${entry.author ? html`<span class="plug-meta">${S.plugins_by} ${entry.author}</span>` : null}
    </div>
    ${entry.description ? html`<div class="plug-desc">${entry.description}</div>` : null}
    ${entry.loadable
      ? null
      : html`<div class="plug-error">${S.plugins_not_loadable}: ${entry.error}</div>`}
    <div class="plug-actions">
      <button disabled=${!canToggle} onClick=${() => onToggle(entry.id, !on)}>
        ${on ? S.plugins_disable : S.plugins_enable}</button>
      <button disabled=${!canReload} onClick=${() => onReload(entry.id)}>
        ${S.plugins_reload}</button>
    </div>
  </div>`;
}

export function PluginsScreen({ entries, activeIds, isLocal, safeMode, onToggle, onReload }) {
  const list = entries || [];
  const running = activeIds || [];
  return html`<div class="set-section plugins-screen">
    ${safeMode
      ? html`<div class="plugins-safe">${S.plugins_safe_mode}</div>`
      : null}
    ${isLocal ? null : html`<div class="net-hint">${S.plugins_local_only}</div>`}
    ${list.length
      ? list.map((e) => html`<${PluginRow} key=${e.id} entry=${e}
          active=${running.includes(e.id)} isLocal=${isLocal}
          onToggle=${onToggle} onReload=${onReload} />`)
      : html`<div class="sidebar-empty">${S.plugins_none}</div>`}
    <div class="plug-hint">${S.plugins_folder_hint}</div>
  </div>`;
}

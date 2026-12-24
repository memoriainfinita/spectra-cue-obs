// SPDX-License-Identifier: GPL-3.0
// Settings dialog: left-hand navigation plus one of the existing panels on the
// right. The panels are reused untouched -- only where they mount changes.
//
// The navigation is split in two labelled blocks because persistence differs:
// "Show" sections are saved inside the .spectra file, "Application" sections
// belong to this installation.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { Modal } from "/modal.js";
import { Dropdown } from "/dropdown.js";
import { settingsBlocks, resolveSettingsSection } from "/settings_nav.mjs";
import { BusPanel } from "/buses.js";
import { OscDestinationsPanel } from "/osc_destinations.js";
import { HttpDestinationsPanel } from "/http_destinations.js";
import { MidiDestinationsPanel } from "/midi_destinations.js";
import { FeedbackPanel } from "/feedback.js";
import { TriggersPanel } from "/triggers.js";
import { PluginsScreen } from "/plugins_screen.js";
import { PluginView } from "/plugin_view.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const MONITORING = ["none", "monitor_only", "monitor_and_output"];

// Settings of this installation that apply at once. The host owns the values
// and refuses the command off loopback, so a panel on the network reads them.
function GeneralSection({ values, isLocal, onSave }) {
  if (!values) return null;
  const why = isLocal ? null : S.settings_local_only;
  const seconds = (key, label, min, max) => html`<label>${label}
    <input type="number" min=${min} max=${max} step="any" disabled=${!isLocal} title=${why}
      key=${key + values[key]} defaultValue=${values[key] / 1000}
      onChange=${(e) => {
        const s = parseFloat(e.target.value);
        if (!Number.isFinite(s)) { e.target.value = values[key] / 1000; return; }
        const ms = Math.round(Math.min(max, Math.max(min, s)) * 1000);
        e.target.value = ms / 1000;
        onSave({ [key]: ms });
      }} /></label>`;
  return html`<div class="set-section set-general">
    ${seconds("panic_fade_ms", S.set_panic_fade, 0, 60)}
    ${seconds("autosave_interval_ms", S.set_autosave, 5, 3600)}
    <label title=${why || S.set_monitoring_title}>${S.set_monitoring}
      <${Dropdown} id="set-monitoring" value=${values.default_monitoring} disabled=${!isLocal}
        options=${MONITORING.map((m) => ({ value: m, label: S["enum_" + m] }))}
        onChange=${(v) => onSave({ default_monitoring: v })} /></label>
  </div>`;
}

// Shown even with nothing to offer, saying why -- a block that
// silently vanishes reads as a failure.
function NetworkSection({ lanUrls, isLocal, netCopied, netPortMsg, onCopyUrl, onSavePort,
                          ports, oscPortMsg, onSaveOscPort }) {
  // The configured port, not the one in the address bar: when it was taken at
  // startup the panel is being served from another.
  return html`<div class="set-section">
    <div class="net-hint">${S.network_hint}</div>
    ${/* The host puts the address a device on the network would actually reach
          first. The machine that runs OBS easily has four -- LAN, VPN,
          VirtualBox, WSL -- and a flat list of four asks you to guess. The rest stay one
          click away rather than hidden: the guess can miss, and then the only
          address that works is one of those. */ null}
    ${lanUrls.length
      ? html`<div class="net-urls">
          ${lanUrls.slice(0, 1).map((u) => html`<div class="net-url-row">
            <span class="net-url">${u}</span>
            <button onClick=${() => onCopyUrl(u)}>${netCopied === u ? S.copied : S.copy}</button>
          </div>`)}
          ${lanUrls.length > 1
            ? html`<details class="net-more">
                <summary>${S.network_other_addresses}</summary>
                ${lanUrls.slice(1).map((u) => html`<div class="net-url-row">
                  <span class="net-url">${u}</span>
                  <button onClick=${() => onCopyUrl(u)}>${netCopied === u ? S.copied : S.copy}</button>
                </div>`)}
              </details>`
            : null}
        </div>`
      : html`<div class="net-hint">${S.network_no_lan}</div>`}
    ${isLocal
      ? html`<div class="net-port">
          <${PortField} label=${S.network_port} onSave=${onSavePort} msg=${netPortMsg}
            value=${ports.network_port || parseInt(location.port, 10) || 4470} />
        </div>
        <div class="net-port">
          <${PortField} label=${S.network_osc_port} onSave=${onSaveOscPort} msg=${oscPortMsg}
            value=${ports.osc_input_port || 9000} />
        </div>`
      : html`<div class="net-hint">${S.network_port_local_only}</div>`}
  </div>`;
}

// The value is read from the input when saving: a variable tracked in the render
// function resets on every repaint, and the panel repaints on every event.
function PortField({ label, value, msg, onSave }) {
  return html`<label>${label}
      <input type="number" min="1" max="65535" key=${value} defaultValue=${value} /></label>
    <button aria-label=${S.save_show + ": " + label}
      onClick=${(e) => onSave(parseInt(
        e.currentTarget.parentElement.querySelector("input").value, 10) || 0)}>${S.save_show}</button>
    ${msg ? html`<span class="net-hint" role="status">${msg}</span>` : null}`;
}

function Body(props) {
  const { st, section, ports, learningId, onLearn } = props;
  switch (section) {
    case "buses": return html`<${BusPanel} st=${st} />`;
    case "osc": return html`<${OscDestinationsPanel} st=${st} />`;
    case "http": return html`<${HttpDestinationsPanel} st=${st} />`;
    case "midi": return html`<${MidiDestinationsPanel} st=${st} ports=${ports} />`;
    case "feedback": return html`<${FeedbackPanel} st=${st} />`;
    case "control":
      return html`<${TriggersPanel} st=${st} learningId=${learningId} onLearn=${onLearn} />`;
    case "general":
      return html`<${GeneralSection} values=${(st.hostStatus || {}).settings}
        isLocal=${props.isLocal} onSave=${props.onSaveSettings} />`;
    case "network":
      return html`<${NetworkSection} lanUrls=${props.lanUrls} isLocal=${props.isLocal}
        netCopied=${props.netCopied} netPortMsg=${props.netPortMsg}
        onCopyUrl=${props.onCopyUrl} onSavePort=${props.onSavePort}
        ports=${(st.hostStatus || {}).settings || {}}
        oscPortMsg=${props.oscPortMsg} onSaveOscPort=${props.onSaveOscPort} />`;
    case "plugins":
      return html`<${PluginsScreen} entries=${props.pluginEntries}
        activeIds=${props.pluginActiveIds} isLocal=${props.isLocal}
        safeMode=${props.pluginSafeMode}
        onToggle=${props.onTogglePlugin} onReload=${props.onReloadPlugin} />`;
    default: {
      // Anything else is a plugin's own section. It cannot be an unknown id:
      // resolveSettingsSection already sent those back to the first section.
      const pv = (props.pluginViews || []).find((c) => c.key === section);
      return pv
        ? html`<${PluginView} contribution=${pv} st=${st} onError=${props.onPluginError} />`
        : null;
    }
  }
}

export function SettingsDialog(props) {
  const section = resolveSettingsSection(props.section, props.pluginSections);
  return html`<${Modal} id="settings" label=${S.settings} onClose=${props.onClose} closeOnBackdrop=${true}
      className="modal-wide">
    <p class="modal-title">${S.settings}</p>
    <div class="set-layout">
      <nav class="set-nav" aria-label=${S.settings}>
        ${settingsBlocks(props.pluginSections).map((b) => html`
          <div class="set-block" key=${b.block}>
            <div class="set-block-label">${S["settings_" + b.block] || b.block}</div>
            ${b.sections.map((s) => html`<button key=${s.id}
              aria-current=${s.id === section ? "page" : null}
              class=${"set-nav-item" + (s.id === section ? " active" : "")}
              onClick=${() => props.setSection(s.id)}>${S[s.stringKey] || s.label || s.id}</button>`)}
          </div>`)}
      </nav>
      <div class="set-body">
        <${Body} ...${props} section=${section} />
      </div>
    </div>
    <div class="modal-buttons"><button onClick=${props.onClose}>${S.close}</button></div>
  <//>`;
}

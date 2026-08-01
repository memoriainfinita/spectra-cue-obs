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
import { settingsBlocks, resolveSettingsSection } from "/settings_nav.mjs";
import { BusPanel } from "/buses.js";
import { OscDestinationsPanel } from "/osc_destinations.js";
import { HttpDestinationsPanel } from "/http_destinations.js";
import { MidiDestinationsPanel } from "/midi_destinations.js";
import { FeedbackPanel } from "/feedback.js";
import { TriggersPanel } from "/triggers.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// The network section is the only one authored here: the others are panels that
// already existed. Shown even with nothing to offer, saying why -- a block that
// silently vanishes reads as a failure.
function NetworkSection({ lanUrls, isLocal, netCopied, netPortMsg, onCopyUrl, onSavePort }) {
  let portVal = parseInt(location.port, 10) || 4470;
  return html`<div class="set-section">
    <div class="net-hint">${S.network_hint}</div>
    ${lanUrls.length
      ? html`<div class="net-urls">
          ${lanUrls.map((u) => html`<div class="net-url-row">
            <span class="net-url">${u}</span>
            <button onClick=${() => onCopyUrl(u)}>${netCopied === u ? S.copied : S.copy}</button>
          </div>`)}
        </div>`
      : html`<div class="net-hint">${S.network_no_lan}</div>`}
    ${isLocal
      ? html`<div class="net-port">
          <label>${S.network_port}
            <input type="number" min="1" max="65535" defaultValue=${portVal}
              onChange=${(e) => (portVal = parseInt(e.target.value, 10) || 0)} /></label>
          <button onClick=${() => onSavePort(portVal)}>${S.save_show}</button>
          ${netPortMsg ? html`<span class="net-hint">${netPortMsg}</span>` : null}
        </div>`
      : html`<div class="net-hint">${S.network_port_local_only}</div>`}
  </div>`;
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
    default:
      return html`<${NetworkSection} lanUrls=${props.lanUrls} isLocal=${props.isLocal}
        netCopied=${props.netCopied} netPortMsg=${props.netPortMsg}
        onCopyUrl=${props.onCopyUrl} onSavePort=${props.onSavePort} />`;
  }
}

export function SettingsDialog(props) {
  const section = resolveSettingsSection(props.section);
  return html`<${Modal} id="settings" onClose=${props.onClose} closeOnBackdrop=${true}
      className="modal-wide">
    <p class="modal-title">${S.settings}</p>
    <div class="set-layout">
      <nav class="set-nav">
        ${settingsBlocks().map((b) => html`
          <div class="set-block" key=${b.block}>
            <div class="set-block-label">${S["settings_" + b.block] || b.block}</div>
            ${b.sections.map((s) => html`<button key=${s.id}
              class=${"set-nav-item" + (s.id === section ? " active" : "")}
              onClick=${() => props.setSection(s.id)}>${S[s.stringKey] || s.id}</button>`)}
          </div>`)}
      </nav>
      <div class="set-body">
        <${Body} ...${props} section=${section} />
      </div>
    </div>
    <div class="modal-buttons"><button onClick=${props.onClose}>${S.close}</button></div>
  <//>`;
}

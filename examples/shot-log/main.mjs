// SPDX-License-Identifier: GPL-3.0
// Reference plugin: a log of the cues fired this session.
//
// Small on purpose, and complete on purpose: a view, a command, an event
// subscription and per-plugin storage, which is every part of the contract a
// plugin normally needs. It touches no hardware, so it verifies anywhere.
//
// What it deliberately does NOT show is the declarative axis
// (ctx.declareTrigger / ctx.declareFeedback). The only hardware-free example
// would be "this MIDI note fires GO", which the Triggers screen already does
// with two clicks and no plugin -- it would teach the syntax and no reason. See
// documentation/plugin-api.md for that half.
import { isShot, append, trim, limitFrom } from "./shot_list.mjs";

// Preact and htm come from the panel, never from a copy of your own: two Preact
// instances in one page make hooks fail in ways that do not point at the cause.
// This is the single most useful line in this file.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";

const html = htm.bind(h);

let shots = [];
let limit = 20;

export async function activate(ctx) {
  // Stored data is whatever survived the last session, so it is read through a
  // function that copes with nothing and with garbage.
  limit = limitFrom(await ctx.store.get());

  ctx.addView({
    id: "log",
    label: "Shots",
    slot: "sidebar",
    render: () => html`
      <div class="shot-log">
        ${shots.length === 0
          ? html`<div class="shot-log-empty">No cues fired yet.</div>`
          : shots.map((s) => html`
              <div class="shot-log-row" key=${s.at + s.cue_id}>
                <span class="shot-log-time">${s.at}</span>
                <span class="shot-log-cue">${s.cue_id}</span>
              </div>`)}
      </div>`,
  });

  ctx.addCommand({
    id: "clear",
    label: "Clear shot log",
    run: () => {
      shots = [];
      ctx.notice("Shot log cleared", "info");
    },
  });

  ctx.addView({
    id: "settings",
    label: "Shot log",
    slot: "settings",
    render: () => html`
      <div class="shot-log-settings">
        <label>
          Remember
          <input
            type="number" min="1" max="500" value=${limit}
            onChange=${async (e) => {
              limit = limitFrom({ limit: e.target.value }, limit);
              shots = trim(shots, limit);
              // Persisted immediately rather than on some later close: there is
              // no "apply" here to hang it off, and a setting that silently did
              // not stick would be worse than one that failed loudly.
              await ctx.store.set({ limit });
            }} />
          cues
        </label>
      </div>`,
  });

  // Panel-lifetime, and that is right for this: it is a monitor. If it had to
  // keep working with the panel closed it would have to be declared, and it
  // could not paint anything, because there would be nobody to paint to.
  ctx.onEvent((ev) => {
    if (!isShot(ev)) return;
    shots = append(shots, { cue_id: ev.cue_id, at: new Date().toLocaleTimeString() }, limit);
  });
}

export function deactivate() {
  // Only what this file built for itself. The view, the command and the event
  // subscription all went through ctx, so the host has already undone them.
  shots = [];
}

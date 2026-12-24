// SPDX-License-Identifier: GPL-3.0
import { h, render } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd, fetchSnapshot, connectEvents, loadStrings, getDescriptors, getMidiPorts, getPlugins, authCheck } from "/api.js";
import { classifyDisconnect, STALE_TOKEN } from "/connection.mjs";
import { isLocalHost } from "/is_local.mjs";
import { setNoticer as setCmdNoticer, postNoticed } from "/cmd_notice.mjs";
import { createStore } from "/store.js";
import { Inspector, setStrings as setInspectorStrings,
         setNotifier as setInspectorNotifier } from "/inspector.js";
import { setStrings as setBusStrings } from "/buses.js";
import { setStrings as setOscStrings } from "/osc_destinations.js";
import { setStrings as setHttpStrings } from "/http_destinations.js";
import { setStrings as setMidiStrings } from "/midi_destinations.js";
import { setStrings as setFeedbackStrings } from "/feedback.js";
import { setStrings as setTriggerStrings } from "/triggers.js";
import { TimelinePanel, timelineAvailable, setStrings as setTimelineStrings } from "/timeline.js";
import { ActionButtonsPanel, setStrings as setABStrings } from "/action_buttons.js";
import { Sidebar, setStrings as setSidebarStrings } from "/sidebar.js";
import { WaveformPanel, waveformAvailable, setStrings as setWaveformStrings } from "/waveform.js";
import { WarpPanel, warpAvailable, setStrings as setWarpStrings } from "/warp.js";
import { setRedraw as setWaveformRedraw } from "/waveform_data.js";
import { resolveButtonCue, activeSet } from "/action_buttons.mjs";
import { formatMs, parseTime } from "/timefmt.mjs";
import { LAYOUT_KEY, LAYOUT_DEFAULTS, parseLayout, serializeLayout, clampBottomHeight, clampButtonsWidth, clampSidebarWidth } from "/layout.mjs";
import { bottomTabIds, resolveBottomTab, sidebarTabIds, resolveSidebarTab } from "/panel_tabs.mjs";
import { findCue, computeMove, computeMultiMove, resolveDropTarget } from "/dnd_drop.mjs";
import { cloneBlock, collectRefNames, makeIdMinter, maxCueNumber } from "/cue_clone.mjs";
import { emptySelection, selectOne, toggleOne, selectRange, isSelected,
         normalize, reconcile, onPlayheadMoved, movingEnd } from "/selection.mjs";
import { Dropdown, setDropdownRedraw } from "/dropdown.js";
import { iconForCue, ICONS } from "/cue_icons.mjs";
import { icon } from "/ui_icons.mjs";
import { obsTargetLabel } from "/obs_fields.mjs";
import { rowColors } from "/cue_color.mjs";
import { rowMarkers } from "/cue_status.mjs";
import { classifyKey } from "/key_gate.mjs";
import { undoLabel, typeLabel, fill } from "/i18n.mjs";
import { pressable, arrowStep } from "/a11y.mjs";
import { copyText } from "/clipboard.mjs";
import { anyModalOpen } from "/modal_stack.mjs";
import { Modal } from "/modal.js";
import { SettingsDialog, setStrings as setSettingsStrings } from "/settings.js";
import { createRegistry } from "/plugin_registry.mjs";
import { createPluginHost } from "/plugin_host.js";
import { setStrings as setPluginApiStrings } from "/plugin_api.js";
import { PluginView, setStrings as setPluginViewStrings } from "/plugin_view.js";
import { setStrings as setPluginsScreenStrings } from "/plugins_screen.js";

const html = htm.bind(h);
const store = createStore();
const pluginRegistry = createRegistry();
// A plugin failure is a Log row, not a toast: ctx.notice is what a plugin says
// on purpose, and turning every internal throw into a sticky toast would fill
// the screen mid-show because of a third party.
// URL parameter only, deliberately: it does not survive a reload, so nobody
// has to remember to clear it, and there is no persisted mark left behind if
// the panel dies before it could.
const SAFE_MODE = new URLSearchParams(location.search).has("safe");
// The port is only editable from the local dock (the host gates the change to
// loopback); LAN clients get a read-only list. Declared here rather than beside
// its other use because createPluginHost below reads it at module evaluation,
// and a const read before its declaration is a ReferenceError, not undefined.
const IS_LOCAL = isLocalHost(location.hostname);
const pluginHost = createPluginHost({
  safeMode: SAFE_MODE,
  local: IS_LOCAL,
  registry: pluginRegistry,
  postCmd,
  getState: () => store.getState(),
  notice: (message, severity) => store.setNotice(message, severity),
  onError: reportPluginError,
});
// Shared with the view boundary, so a render failure and an activate failure
// reach the Log in the same shape.
function reportPluginError(pluginId, message) {
  console.error("plugin " + pluginId + ": " + message);
  store.appendLog({ type: "plugin_error", message: pluginId + ": " + message });
}
let S = {};   // strings
const uiState = { renumberOpen: false, bottomTab: "inspector", zoom: 100, editing: null, midiPorts: [],
                  layout: { ...LAYOUT_DEFAULTS }, drag: null, abEdit: false, abPage: 0,
                  sidebarTab: "lists", editingListId: null, editingSetId: null,
                  waveformView: null, wfSelId: null, warpPreview: null,
                  previewState: null, previewPoll: null,
                  settingsOpen: false, settingsSection: "buses", netCopied: null,
                  waveformEnvMode: false, waveformEnvLane: "volume", envLive: null,
                  // The selected set lives here and not in the store: it is the
                  // working set of this panel, not news from the host.
                  selection: emptySelection(),
                  // The clipboard is this panel's too, and deliberately survives
                  // show_loaded: carrying a block into another show is the point.
                  clipboard: null };
// Injected by the bridge into index.html; the LAN URLs the panel is reachable at.
const LAN_URLS = Array.isArray(window.SPECTRA_LAN_URLS) ? window.SPECTRA_LAN_URLS : [];
function setUi(patch) { Object.assign(uiState, patch); draw(store.getState()); }
function setRenumberOpen(v) { uiState.renumberOpen = v; draw(store.getState()); }
function setSettingsOpen(v) {
  if (v) { uiState.netPortMsg = null; uiState.oscPortMsg = null; }
  // Closing the dialog must disarm Learn. startLearn runs a 120 ms poll that
  // only stops on capture, so an abandoned Learn would keep polling and would
  // eventually rewrite a binding with the dialog long closed.
  if (!v) stopLearn();
  uiState.settingsOpen = v;
  draw(store.getState());
}
function setSettingsSection(v) {
  if (v !== "control") stopLearn();   // its button is no longer on screen
  uiState.settingsSection = v;
  draw(store.getState());
}
async function saveNetworkPort(port) {
  const r = await postCmd("set_network_port", { port });
  uiState.netPortMsg = r.ok ? S.network_port_saved : S.network_port_bad;
  draw(store.getState());
}
async function saveOscPort(port) {
  const r = await postCmd("set_osc_input_port", { port });
  uiState.oscPortMsg = r.ok ? S.network_port_saved : S.network_port_bad;
  draw(store.getState());
}
async function saveSettings(patch) {
  await postNoticed(postCmd, "set_app_settings", patch, S.act_set_app_settings, S);
  store.refreshHostStatus();   // the host's values, whether it took them or not
}
async function refreshPlugins() {
  try { pluginHost.setPlugins(await getPlugins()); }
  catch (e) { console.error("plugins", e); pluginHost.setPlugins([]); }
}

// Exported: the plugins screen (phase 3) drives the lifecycle through these.
export async function setPluginEnabled(id, enabled) {
  const r = await postCmd(enabled ? "enable_plugin" : "disable_plugin", { id });
  if (!r || !r.ok) { store.setNotice(S.plugin_toggle_failed, "error"); return false; }
  await refreshPlugins();
  const ok = enabled ? await pluginHost.activate(id) : await pluginHost.deactivate(id);
  draw(store.getState());
  return ok;
}

export async function reloadPlugin(id) {
  await postCmd("reload_plugin", { id });
  await refreshPlugins();
  const ok = await pluginHost.reload(id);
  draw(store.getState());
  return ok;
}

async function copyUrl(u) {
  // "Copied" only if something was copied: on the LAN panel there is no
  // navigator.clipboard (plain HTTP is not a secure context), and saying it
  // copied there was a lie you only found out about on paste.
  // "error" severity on purpose: the message tells you to select the address and
  // copy it by hand, and at the default severity it cleared itself after 3 s,
  // before anyone could act on it.
  const ok = await copyText(u, { clipboard: navigator.clipboard, doc: document });
  if (!ok) { store.setNotice(S.copy_failed, "error"); return; }
  uiState.netCopied = u; draw(store.getState());
  setTimeout(() => { if (uiState.netCopied === u) { uiState.netCopied = null; draw(store.getState()); } }, 1200);
}
function setEditing(v) { uiState.editing = v; draw(store.getState()); }
function setBottomTab(v) { uiState.bottomTab = v; draw(store.getState()); }
function setSidebarTab(v) { uiState.sidebarTab = v; draw(store.getState()); }
function setEditingListId(v) { uiState.editingListId = v; draw(store.getState()); }
function setEditingSetId(v) { uiState.editingSetId = v; draw(store.getState()); }
function setZoom(z) { uiState.zoom = Math.max(20, Math.min(600, z)); draw(store.getState()); }
function setWaveformView(v) { uiState.waveformView = v; draw(store.getState()); }
function setWaveformEnvLane(lane) {
  // Selecting a lane turns editing on for it; clicking the active lane toggles off.
  if (uiState.waveformEnvMode && uiState.waveformEnvLane === lane) {
    uiState.waveformEnvMode = false;
  } else {
    uiState.waveformEnvLane = lane; uiState.waveformEnvMode = true;
  }
  uiState.envLive = null;
  draw(store.getState());
}
let envRaf = 0;
function setEnvLive(v) {
  uiState.envLive = v;
  if (!envRaf) envRaf = requestAnimationFrame(() => { envRaf = 0; draw(store.getState()); });
}
function stopPreviewPoll() {
  if (uiState.previewPoll) { clearInterval(uiState.previewPoll); uiState.previewPoll = null; }
  uiState.previewState = null;
}
function setWarpPreview(v) {
  uiState.warpPreview = v;
  stopPreviewPoll();
  if (v) {
    // Poll the isolated preview's transport state to drive the scrub head. The
    // server tears the preview down on selection/tab change; when it reports
    // inactive we stop and clear so the toggle reflects reality.
    uiState.previewPoll = setInterval(async () => {
      const r = await postCmd("preview_state");
      const s = r && r.ok ? r.data : null;
      uiState.previewState = s;
      if (!s || !s.active) { stopPreviewPoll(); uiState.warpPreview = null; }
      draw(store.getState());
    }, 120);
  }
  draw(store.getState());
}
function stopLearnPoll() {
  if (uiState.learnPoll) { clearInterval(uiState.learnPoll); uiState.learnPoll = null; }
}
// Only what this panel armed: another one may be learning, and it is not ours
// to disarm.
function stopLearn() {
  if (!uiState.learningId) return;
  stopLearnPoll();
  uiState.learningId = null;
  postCmd("learn_stop");
}
async function startLearn(binding) {
  const id = binding.id;
  if (uiState.learningId === id) { stopLearn(); draw(store.getState()); return; }
  stopLearnPoll();
  uiState.learningId = id;
  draw(store.getState());
  await postCmd("learn_start");
  if (uiState.learningId !== id) return;   // cancelled while it was on its way
  // Poll the captured message; when one arrives, write it as this binding's
  // source and disarm. Mold: the warp-preview poll.
  uiState.learnPoll = setInterval(async () => {
    const r = await postCmd("learn_poll");
    if (uiState.learningId !== id) return;
    const d = r && r.ok ? r.data : null;
    if (d && d.captured) {
      stopLearn();
      // The binding as it is now, not as it was when Learn was pressed: an edit
      // made while listening would be undone by the old copy.
      const show = store.getState().show;
      const now = ((show && show.triggers) || []).find((t) => t.id === id);
      if (now) await postNoticed(postCmd, "edit_trigger",
        { trigger: { ...now, source: d.source } }, S.act_edit_trigger, S);
      draw(store.getState());
    } else if (d && d.learning === false) {
      // Another panel disarmed it: nothing is going to arrive here.
      stopLearnPoll();
      uiState.learningId = null;
      draw(store.getState());
    }
  }, 120);
}
function setLayout(patch, persist) {
  Object.assign(uiState.layout, patch);
  if (persist) localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  draw(store.getState());
}
function toggleWaveformStereo() {
  setLayout({ waveformStereo: !uiState.layout.waveformStereo }, true);
}

let suppressClick = false;   // set after a real drag so the trailing click skips select
const DRAG_THRESHOLD = 4;

function dropZoneFor(rect, clientY, isGroup) {
  const rel = (clientY - rect.top) / rect.height;
  if (isGroup) return rel < 0.34 ? "before" : rel > 0.66 ? "after" : "into";
  return rel < 0.5 ? "before" : "after";
}

function onRowPointerDown(e, cue) {
  if (e.button !== 0) return;
  if (e.target.closest(".actions, .group-toggle, input, select, .cell-edit")) return;
  // Dragging a row that is not in the set resets the set to it: believing you
  // are dragging one cue and taking twelve is the worst accident here.
  // Modifier-held presses are exempt: they are the add and range gestures, and
  // resetting here would undo the ctrl-click before its own click handler ran
  // and would throw away the anchor a shift-click is about to reach from.
  if (!e.shiftKey && !e.ctrlKey && !e.metaKey && !isSelected(uiState.selection, cue.id)) {
    uiState.selection = selectOne(uiState.selection, cue.id);
    postCmd("select", { cue_id: cue.id });
  }
  const startX = e.clientX, startY = e.clientY;
  let dragging = false;
  const move = (ev) => {
    if (!dragging) {
      if (Math.hypot(ev.clientX - startX, ev.clientY - startY) < DRAG_THRESHOLD) return;
      dragging = true;
      document.body.classList.add("dragging");   // suppress text selection while dragging
    }
    const el = document.elementFromPoint(ev.clientX, ev.clientY);
    const abCell = (uiState.abEdit && !uiState.layout.buttonsHidden)
      ? (el && el.closest(".ab-cell")) : null;
    const row = el && el.closest("tr.cue");
    if (abCell) {
      // Dragging a cue over an Action Buttons cell: highlight the target button.
      uiState.drag = { id: cue.id, overId: null, zone: null,
                       abCell: { r: +abCell.dataset.r, c: +abCell.dataset.c } };
    } else if (row && row.dataset.cueId) {
      const over = findCue(store.getState().show, row.dataset.cueId);
      const zone = dropZoneFor(row.getBoundingClientRect(), ev.clientY,
                               over && over.group_mode && over.group_mode !== "none");
      uiState.drag = { id: cue.id, overId: row.dataset.cueId, zone };
    } else {
      uiState.drag = { id: cue.id, overId: null, zone: null };
    }
    draw(store.getState());
  };
  const cancel = () => { cleanup(); uiState.drag = null; draw(store.getState()); };
  const up = (ev) => {
    cleanup();
    const d = uiState.drag;
    uiState.drag = null;
    // Drop onto an Action Buttons cell (Edit mode) assigns a reference button.
    if (dragging && uiState.abEdit && !uiState.layout.buttonsHidden) {
      const el = document.elementFromPoint(ev.clientX, ev.clientY);
      const abCell = el && el.closest(".ab-cell");
      if (abCell) {
        suppressClick = true;
        setTimeout(() => (suppressClick = false), 0);
        postCmd("set_button", { action: "assign_ref", page: uiState.abPage,
          row: +abCell.dataset.r, col: +abCell.dataset.c, cue_id: cue.id });
        draw(store.getState());
        return;
      }
    }
    if (dragging && d && d.overId) {
      const st = store.getState();
      const ids = selectedIds(st);
      const target = ids.length > 1
        ? computeMultiMove(st.show, ids, d.overId, d.zone)
        : computeMove(st.show, d.id, d.overId, d.zone);
      if (target) {
        suppressClick = true;
        setTimeout(() => (suppressClick = false), 0);   // don't let the flag stick
        if (ids.length > 1) postCmd("move_cues", { cue_ids: ids, location: target });
        else postCmd("move_cue", { cue_id: d.id, location: target });
      }
    }
    draw(store.getState());
  };
  const onKey = (ke) => { if (ke.key === "Escape") cancel(); };
  function cleanup() {
    document.body.classList.remove("dragging");
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    document.removeEventListener("keydown", onKey);
  }
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
  document.addEventListener("keydown", onKey);
}

// Where a new or pasted block lands: after the last cue of the selection, at
// its own level, or the end of the active list when nothing is selected. After
// the LAST of the block and not after the anchor, because landing in the middle
// of what you just selected reads as a mistake.
function insertLocation(st) {
  const ids = selectedIds(st);
  // Document order, not visible order: a cue inside a collapsed group is absent
  // from visibleIds, so indexOf answers -1 and the wrong cue is picked as last.
  const order = allCueIds(st);
  const selId = ids.length
    ? ids.slice().sort((a, b) => order.indexOf(a) - order.indexOf(b)).pop()
    : st.playheads[st.activeListId];
  const sel = selId && st.show ? locate(st.show, selId) : null;
  return sel ? { list_id: sel.listId, parent_id: sel.parentId, index: sel.index + 1 }
             : undefined;
}

// Add a cue of `type` (group carries a mode) after the current selection, or at
// the list end when nothing is selected. Mirrors the old Toolbar add().
function addCueOfType(type, mode) {
  const location = insertLocation(store.getState());
  postCmd("add_cue", { type, ...(mode ? { mode } : {}), ...(location ? { location } : {}) });
}

// --- Clipboard -------------------------------------------------------------
// It lives in the panel, not the show: two panels are two people working, and
// one shared clipboard would have them overwriting each other mid-show.

// Ids to select once the resync has landed. Applied there and not here: the
// reconciliation intersects against the snapshot it already holds, so a
// selection set now would be wiped by the very refresh that reveals the cues.
let pendingSelect = null;

function blockFromSelection(st) {
  const ids = selectedIds(st);
  if (!ids.length) return null;
  const order = allCueIds(st);
  const sorted = ids.slice().sort((a, b) => order.indexOf(a) - order.indexOf(b));
  const cues = sorted.map((id) => findCue(st.show, id)).filter(Boolean);
  if (!cues.length) return null;
  // The names the referenced ids stand for, captured while this show is still
  // in hand: a cue carries only ids, and the name is what survives the trip.
  return { cues, refNames: collectRefNames(cues, st.show, st.descriptors) };
}

function copyCues() {
  const st = store.getState();
  const block = blockFromSelection(st);
  if (!block) return;
  uiState.clipboard = block;
  store.setNotice(block.cues.length === 1
    ? (S.clip_copied_one || "1 cue copied")
    : (S.clip_copied || "{n} cues copied").replace("{n}", String(block.cues.length)));
}

function cutCues() {
  const st = store.getState();
  const block = blockFromSelection(st);
  if (!block) return;
  uiState.clipboard = block;
  // deleteCues asks first if any of them is playing. Cancelling that leaves the
  // clipboard loaded, which is right: the copy happened, only the delete did not.
  deleteCues(st, selectedIds(st));
}

async function insertClone(block, location) {
  const st = store.getState();
  const out = cloneBlock(block.cues, { newId: makeIdMinter(),
                                       startNumber: maxCueNumber(st.show) + 1,
                                       show: st.show, descriptors: st.descriptors,
                                       refNames: block.refNames });
  const body = { cues: out.cues, ...(location ? { location } : {}) };
  // Measured before sending: past the bridge's cap the connection is cut
  // mid-upload and fetch reports a broken socket without ever reading the
  // status, so the named error has to come from this side.
  if (JSON.stringify(body).length > 900000) {
    store.setNotice(S.clip_too_big, "error");
    return;
  }
  const r = await postCmd("add_cues", body);
  // The bridge's own reason, verbatim. This used to report the size error for
  // every rejection, so a numbering clash read as "too much to paste at once"
  // and the real cause never reached the panel.
  if (!r.ok) {
    store.setNotice((S.clip_failed || "Paste failed: {reason}")
                      .replace("{reason}", r.error || "unknown"), "error");
    return;
  }
  // "error" severity, so it waits to be dismissed: a plain notice clears itself
  // after 3 s, and a reference dropped on the way in must not scroll past.
  if (out.notes.length)
    store.setNotice((S.clip_relinked || "").replace("{n}", String(out.notes.length)), "error");
  pendingSelect = (r.data && r.data.cue_ids) || null;
}

function pasteCues() {
  if (!uiState.clipboard) { store.setNotice(S.clip_empty); return; }
  insertClone(uiState.clipboard, insertLocation(store.getState()));
}

function duplicateCues() {
  const st = store.getState();
  const block = blockFromSelection(st);
  if (!block) return;
  insertClone(block, insertLocation(st));   // deliberately does not touch the clipboard
}

// Palette gesture: click (no drag) adds after the selection; a drag past the
// threshold paints the same before/after/into drop zones as a move and, on drop
// over a row, adds the cue at that location. Mirrors onRowPointerDown but posts
// add_cue instead of move_cue and starts from a palette icon.
function onPalettePointerDown(e, type, mode) {
  if (e.button !== 0) return;
  e.preventDefault();
  const startX = e.clientX, startY = e.clientY;
  let dragging = false;
  const move = (ev) => {
    if (!dragging) {
      if (Math.hypot(ev.clientX - startX, ev.clientY - startY) < DRAG_THRESHOLD) return;
      dragging = true;
      document.body.classList.add("dragging");
    }
    const el = document.elementFromPoint(ev.clientX, ev.clientY);
    const row = el && el.closest("tr.cue");
    if (row && row.dataset.cueId) {
      const over = findCue(store.getState().show, row.dataset.cueId);
      const zone = dropZoneFor(row.getBoundingClientRect(), ev.clientY,
                               over && over.group_mode && over.group_mode !== "none");
      uiState.drag = { addType: type, addMode: mode, overId: row.dataset.cueId, zone };
    } else {
      uiState.drag = { addType: type, addMode: mode, overId: null, zone: null };
    }
    draw(store.getState());
  };
  const up = () => {
    cleanup();
    const d = uiState.drag;
    uiState.drag = null;
    if (!dragging) {
      addCueOfType(type, mode);          // a click
    } else if (d && d.overId) {
      const loc = resolveDropTarget(store.getState().show, d.overId, d.zone);
      if (loc) postCmd("add_cue", { type, ...(mode ? { mode } : {}), location: loc });
    }
    draw(store.getState());
  };
  function cleanup() {
    document.body.classList.remove("dragging");
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
  }
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

// Locate a cue in the show tree: returns { listId, parentId, index, siblings }.
function locate(show, id) {
  for (const l of show.lists) {
    const walk = (cues, parentId) => {
      for (let i = 0; i < cues.length; i++) {
        if (cues[i].id === id) return { listId: l.id, parentId, index: i, siblings: cues };
        const hit = walk(cues[i].children || [], cues[i].id);
        if (hit) return hit;
      }
      return null;
    };
    const hit = walk(l.cues, "");
    if (hit) return hit;
  }
  return null;
}

function moveTo(id, listId, parentId, index) {
  postCmd("move_cue", { cue_id: id, location: { list_id: listId, parent_id: parentId, index } });
}

// Shared by the toolbar and the Delete key. A playing cue asks first; with a
// block, "playing" means any of them, and the question says how many.
function deleteCues(st, ids) {
  if (!ids || ids.length === 0) return;
  const live = ids.filter((id) => st.live[id]);
  const send = () => (ids.length === 1
    ? postCmd("remove_cue", { cue_id: ids[0] })
    : postCmd("remove_cues", { cue_ids: ids }));
  if (live.length) {
    const message = live.length === 1
      ? S.confirm_delete_playing
      : (S.confirm_delete_playing_n || "").replace("{n}", String(live.length));
    store.setConfirm({ message, saveButton: false, action: send });
  } else {
    send();
  }
}

function Toolbar({ st }) {
  const cueId = st.playheads[st.activeListId];
  const loc = cueId && st.show ? locate(st.show, cueId) : null;
  const cue = loc ? loc.siblings[loc.index] : null;
  const types = Object.keys(st.descriptors);
  // Delete takes the whole set; up/down/indent/outdent stay on the anchor for
  // now, since moving a block with them is a move_cues with a computed target.
  const del = () => deleteCues(st, selectedIds(st));
  const up = () => loc && loc.index > 0 &&
      moveTo(cue.id, loc.listId, loc.parentId, loc.index - 1);
  const down = () => loc && loc.index < loc.siblings.length - 1 &&
      moveTo(cue.id, loc.listId, loc.parentId, loc.index + 1);
  const indent = () => {   // into the previous sibling when it is a group
    if (!loc || loc.index === 0) return;
    const prev = loc.siblings[loc.index - 1];
    if (prev.group_mode && prev.group_mode !== "none")
      moveTo(cue.id, loc.listId, prev.id, (prev.children || []).length);
  };
  const outdent = () => {  // after its parent, one level up
    if (!loc || !loc.parentId) return;
    const parentLoc = locate(st.show, loc.parentId);
    if (parentLoc) moveTo(cue.id, parentLoc.listId, parentLoc.parentId, parentLoc.index + 1);
  };
  return html`<div class="toolbar">
    <div class="cue-palette" role="group" aria-label=${S.add_cue}>
      ${[...types.map((t) => ({ type: t, mode: null })),
         { type: "group", mode: "timeline" }].map(({ type, mode }) => html`
        <button class="pal-icon" title=${typeLabel(S, type)} data-type=${type}
          onPointerDown=${(e) => onPalettePointerDown(e, type, mode)}
          onClick=${(e) => { if (e.detail === 0) addCueOfType(type, mode); }}
          dangerouslySetInnerHTML=${{ __html: ICONS[type] || ICONS.unknown }}></button>`)}
    </div>
    <button onClick=${del} disabled=${!cue}>${S.delete_cue}</button>
    <button onClick=${up} disabled=${!cue} title=${S.move_up}>↑</button>
    <button onClick=${down} disabled=${!cue} title=${S.move_down}>↓</button>
    <button onClick=${indent} disabled=${!cue} title=${S.indent}>→</button>
    <button onClick=${outdent} disabled=${!cue} title=${S.outdent}>←</button>
    <button onClick=${() => setRenumberOpen(true)}>${S.renumber}</button>
    <span class="spacer"></span>
    <button title=${undoLabel(S, st.undoLabel)} disabled=${!st.undoLabel}
      onClick=${() => postCmd("undo")}>${S.undo}</button>
    <button title=${undoLabel(S, st.redoLabel)} disabled=${!st.redoLabel}
      onClick=${() => postCmd("redo")}>${S.redo}</button>
  </div>`;
}

// Values are read from the inputs on commit, not tracked while typing: the
// inputs are uncontrolled and keep what you typed, but function-local variables
// reset on every repaint, and the panel repaints on every engine event. Tracking
// them in a closure silently renumbered from 1. Same idiom as EditCell.
function RenumberModal() {
  if (!uiState.renumberOpen) return null;
  const read = (root, sel, dflt) => {
    const el = root && root.querySelector(sel);
    return (parseInt(el && el.value, 10) || dflt);
  };
  return html`<${Modal} id="renumber" label=${S.renumber} onClose=${() => setRenumberOpen(false)} closeOnBackdrop=${true}>
    <p>${S.renumber}</p>
    <label>${S.renumber_start}<input class="rn-start" type="number" defaultValue="1" /></label>
    <label>${S.renumber_step}<input class="rn-step" type="number" defaultValue="1" /></label>
    <div class="modal-buttons">
      <button onClick=${(e) => {
        const dlg = e.target.closest(".modal");
        const start = read(dlg, ".rn-start", 1), step = read(dlg, ".rn-step", 1);
        setRenumberOpen(false);
        postCmd("renumber", { start, step });
      }}>${S.ok}</button>
      <button onClick=${() => setRenumberOpen(false)}>${S.cancel}</button>
    </div>
  <//>`;
}

function showDisplayName(st) {
  if (st.showPath) {
    const base = st.showPath.split(/[\\/]/).pop();
    return base.replace(/\.spectra$/, "");
  }
  return st.show ? st.show.name : S.no_show;
}

// New/Open must not silently drop unsaved changes: confirm, optionally saving
// first. The engine re-guards server-side (force flag), the modal is UX only.
function guarded(message, run) {
  if (!store.getState().modified) { run(false); return; }
  store.setConfirm({ message, action: run });
}

// Saving updates session->show_path on the host but emits no resync-triggering
// event, so the store must refetch the snapshot to learn the new path (and name).
async function saveShow(opts) {
  const r = await postCmd("save_show", opts || {});
  // A never-saved show has no path to write to. The host says so instead of
  // opening Save As by itself: a plain save_show is non-interactive, and a
  // caller that is not the person at the machine would wait on that dialog
  // forever. Asking for Save As is the panel's job, and only once.
  if (!r.ok && r.error === "need_path" && !(opts && opts.save_as))
    return saveShow({ ...(opts || {}), save_as: true });
  if (r.ok) resync();
  return r;
}

// Same rule for the newer-autosave question: the host answers `autosave_newer`
// with the path it resolved and the choice comes back here. Re-sent with the
// answer and with that path, so the file dialog does not run a second time.
async function openShow(opts) {
  const r = await postCmd("open_show", opts || {});
  if (r.ok || r.error !== "autosave_newer") return r;
  const path = r.data && r.data.path;
  store.setConfirm({
    message: S.confirm_autosave,
    choices: [{ label: S.autosave_restore, value: true },
              { label: S.autosave_ignore, value: false }],
    action: (fromAutosave) =>
      postCmd("open_show", { ...(opts || {}), path, from_autosave: fromAutosave }),
  });
  return r;
}

function ConfirmModal({ st }) {
  if (!st.confirm) return null;
  const { message, action, saveButton, discardButton, saveAs, choices } = st.confirm;   // saveButton: false hides Save
  const close = () => store.setConfirm(null);
  return html`<${Modal} id="confirm" label=${message} onClose=${close} closeOnBackdrop=${false}>
    <p>${message}</p>
    <div class="modal-buttons">
      ${/* A question that is not "you have unsaved changes" names its own
            answers: each choice hands its value straight to the action, with no
            save step in between. Cancel stays common to both shapes. */ null}
      ${choices
        ? choices.map((c) => html`<button onClick=${() => { close(); action(c.value); }}>${c.label}</button>`)
        : null}
      ${!choices && saveButton !== false ? html`<button onClick=${async () => {
        const r = await saveShow(saveAs ? { save_as: true } : {});
        if (r.ok) { close(); action(false); }
      }}>${S.save_and_continue}</button>` : null}
      ${!choices && discardButton !== false ? html`<button onClick=${() => { close(); action(true); }}>${S.discard}</button>` : null}
      <button onClick=${close}>${S.cancel}</button>
    </div>
  <//>`;
}

function Transport({ st }) {
  const paused = st.transportPaused;
  return html`<div class="transport">
    <button class="go" onClick=${() => postCmd("go")}>${S.go}</button>
    <button class="panic" onClick=${() => postCmd("panic")}>${S.panic}</button>
    <button class=${paused ? "paused-on" : ""}
      onClick=${() => postCmd(paused ? "resume" : "pause")}>
      ${paused ? S.resume : S.pause}</button>
    <span class="view-group">
      <button class=${"view-toggle " + (uiState.layout.buttonsHidden ? "off" : "on")}
        title=${S.toggle_buttons} aria-pressed=${String(!uiState.layout.buttonsHidden)}
        onClick=${() => setLayout({ buttonsHidden: !uiState.layout.buttonsHidden }, true)}>${S.toggle_buttons}</button>
      <button class=${"view-toggle " + (uiState.layout.bottomHidden ? "off" : "on")}
        title=${S.toggle_bottom} aria-pressed=${String(!uiState.layout.bottomHidden)}
        onClick=${() => setLayout({ bottomHidden: !uiState.layout.bottomHidden }, true)}>${S.toggle_bottom}</button>
      <button class=${"view-toggle " + (uiState.layout.sidebarHidden ? "off" : "on")}
        title=${S.toggle_sidebar} aria-pressed=${String(!uiState.layout.sidebarHidden)}
        onClick=${() => setLayout({ sidebarHidden: !uiState.layout.sidebarHidden }, true)}>${S.toggle_sidebar}</button>
    </span>
    <span class="file-group">
      <button onClick=${() => guarded(S.confirm_new, (force) => postCmd("new_show", force ? { force: true } : {}))}>${S.new_show}</button>
      ${/* Opening and saving reach the machine's filesystem through native file
            dialogs, so the host refuses them off loopback. Left enabled they
            posted, took a 403 and did nothing at all: off loopback these were
            three dead buttons with no explanation. Same treatment the plugins
            screen already gives its switches. */ null}
      <button disabled=${!IS_LOCAL} title=${IS_LOCAL ? "" : S.file_local_only}
        onClick=${() => guarded(S.confirm_open, (force) => openShow(force ? { force: true } : {}))}>${S.open_show}</button>
      <button disabled=${!IS_LOCAL} title=${IS_LOCAL ? "" : S.file_local_only}
        onClick=${() => saveShow()}>${S.save_show}</button>
      <button disabled=${!IS_LOCAL} title=${IS_LOCAL ? "" : S.file_local_only}
        onClick=${() => saveShow({ save_as: true })}>${S.save_as}</button>
    </span>
    <button class="net-btn" title=${S.settings}
      onClick=${() => setSettingsOpen(true)}>${S.settings}</button>
    <span class="show-name">${showDisplayName(st)}
      ${st.modified ? html`<span class="modified-dot" title=${S.unsaved}>●</span>` : null}
    </span>
    <span role="status">${st.connected ? null : st.staleToken
      ? html`<span class="conn stale">${S.session_expired}
          <button onClick=${() => location.reload()}>${S.reload_panel}</button>
        </span>`
      : html`<span class="conn">${S.reconnecting}</span>`}</span>
  </div>`;
}

// Double-click-to-edit cell. Shows `display`; editing swaps in a text input
// seeded with `start`. Enter/blur commits (no-op if unchanged), Escape cancels
// via a DOM flag so the blur that follows skips the commit.
function EditCell({ cue, field, display, start, onCommit, tdStyle }) {
  const ed = uiState.editing;
  if (!ed || ed.cueId !== cue.id || ed.field !== field)
    return html`<td class="editable" style=${tdStyle || ""} onDblClick=${(e) => {
      e.stopPropagation();
      // Freeze the cell at its current width: the input's intrinsic size
      // (~20 chars) would otherwise widen the column while editing.
      setEditing({ cueId: cue.id, field, width: e.currentTarget.offsetWidth });
    }}>${display}</td>`;
  const freeze = ed.width
    ? `width:${ed.width}px;max-width:${ed.width}px;box-sizing:border-box;` : "";
  // Commit runs in the handlers themselves, not via blur: a programmatic
  // blur() is a no-op when the input never held real focus (headless CDP).
  const finish = (el, cancelled) => {
    if (el.dataset.done) return;   // Enter/Escape already handled; skip the blur that follows
    el.dataset.done = "1";
    const v = el.value;
    setEditing(null);
    if (!cancelled && v !== String(start == null ? "" : start)) onCommit(v);
  };
  return html`<td style=${freeze + (tdStyle || "")}><input class="cell-edit" size="1"
    defaultValue=${start == null ? "" : start}
    ref=${(el) => { if (el && !el.dataset.focused) { el.dataset.focused = "1"; el.focus(); el.select(); } }}
    onClick=${(e) => e.stopPropagation()}
    onBlur=${(e) => finish(e.target, e.target.dataset.cancel === "1")}
    onKeyDown=${(e) => {
      if (e.key === "Enter") finish(e.target, false);
      else if (e.key === "Escape") { e.target.dataset.cancel = "1"; finish(e.target, true); }
    }} /></td>`;
}

const NEXT_ACTIONS = ["do_nothing", "trigger_after_postwait", "trigger_after_end"];
const nextActionLabel = (v) => S["na_" + v] || v.replaceAll("_", " ");

// Next-action cell: double-click opens the custom dropdown (native <select>
// interaction corrupts the Preact commit in OBS's CEF). do_nothing shows blank.
function NextActionCell({ cue, commitCue }) {
  const val = cue.next_action || "do_nothing";
  return html`<td class="next"><${Dropdown} id=${"next:" + cue.id} ariaLabel=${S.col_next} className="dd-cell"
    openOn="dblclick" value=${val}
    buttonLabel=${val === "do_nothing" ? "" : nextActionLabel(val)}
    options=${NEXT_ACTIONS.map((v) => ({ value: v, label: nextActionLabel(v) }))}
    onChange=${(v) => commitCue({ next_action: v })} /></td>`;
}

// Middle-truncated path: start shrinks with ellipsis, last path segment stays
// pinned on the right. Non-path targets (no separator) fall back to plain ellipsis.
// The flex lives on an inner wrapper: display:flex directly on the <td> breaks
// table-cell layout in CEF and paints the cell border as a stray mid-row line.
function targetSpans(target) {
  const i = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
  if (i < 0) return html`<span class="t-wrap"><span class="t-full">${target}</span></span>`;
  return html`<span class="t-wrap"><span class="t-start">${target.slice(0, i)}</span><span class="t-end">${target.slice(i)}</span></span>`;
}

// A row is scrubbable if it has a finite duration and is either live or the
// standing-by playhead cue (Load to Time on a stopped cue).
function seekable(cue, st) {
  const dur = st.durations[cue.id];
  if (dur == null) return false;
  const live = st.live[cue.id];
  const isPlayhead = st.playheads[st.activeListId] === cue.id;
  return (live && live.progress != null) || isPlayhead;
}
function seekPct(cue, st) {
  const live = st.live[cue.id];
  return live && live.progress ? (live.progress * 100).toFixed(1) : "0";
}
// Show the progress bar whenever the cue is live (running), even with no finite
// total: an infinite loop reports a per-pass fraction that fills and resets each
// loop, so you can see it running and where it is. Scrub stays gated on seekable.
function showBar(cue, st) {
  const live = st.live[cue.id];
  return (live && live.progress != null) || seekable(cue, st);
}

// The markers are icons from ui_icons.mjs, not the cue-type catalogue: a state
// is not a cue type, which is why the two catalogues stay separate.
const STATUS_TITLE = {
  playhead: "st_playhead", running: "st_running", paused: "st_paused",
  broken: "badge_broken", disarmed: "badge_disarmed",
};

function CueRow({ cue, st, depth }) {
  const live = st.live[cue.id];
  const isPlayhead = st.playheads[st.activeListId] === cue.id;
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  const collapsed = st.collapsed.has(cue.id);
  // The colour rides on custom properties, never on an inline background: an
  // inline style beats every class, which is why the playhead row used to have
  // to drop the cue colour entirely.
  const paint = rowColors(cue.color);
  const rowStyle = paint
    ? `--cue-bg:${paint.bg};--cue-fg:${paint.fg};--cue-fg-dim:${paint.dim}` : "";
  const selected = isSelected(uiState.selection, cue.id);
  const cls = ["cue", isPlayhead ? "playhead" : "", live ? "running" : "",
               paint ? "colored" : "", selected ? "selected" : ""].join(" ");
  const iconKey = iconForCue(cue, st.descriptors);
  const commitCue = (patch) => postCmd("edit_cue", { cue: { ...cue, ...patch } });
  const commitTime = (field) => (v) => {
    const ms = parseTime(v);
    commitCue({ [field]: ms == null ? 0 : ms });
  };
  // Scrub the row: drag previews the bar; the seek commits on release only.
  const onSeekDown = (e) => {
    const dur = st.durations[cue.id];
    if (dur == null) return;
    e.preventDefault(); e.stopPropagation();
    const track = e.currentTarget;
    const bar = track.querySelector(".progress");
    const rect = track.getBoundingClientRect();
    let ratio = 0;
    const move = (ev) => {
      ratio = Math.min(1, Math.max(0, (ev.clientX - rect.left) / rect.width));
      if (bar) bar.style.width = (ratio * 100).toFixed(1) + "%";
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: cue.id, position_ms: Math.round(ratio * dur) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
  return html`
    <tr class=${cls + (uiState.drag && uiState.drag.overId === cue.id ? " drop-" + uiState.drag.zone : "")}
      style=${rowStyle} data-cue-id=${cue.id} aria-current=${isPlayhead ? "true" : null}
      onPointerDown=${(e) => onRowPointerDown(e, cue)}
      onClick=${(e) => {
        if (suppressClick) return;
        if (uiState.abSelected) setUi({ abSelected: null });
        const cst = store.getState();
        if (e.shiftKey) {
          uiState.selection = selectRange(uiState.selection, visibleIds(cst), cue.id);
        } else if (e.ctrlKey || e.metaKey) {
          uiState.selection = toggleOne(uiState.selection, cue.id);
        } else {
          uiState.selection = selectOne(uiState.selection, cue.id);
        }
        // The anchor is the playhead: the host still owns it, and the inspector,
        // waveform and warp keep reading it exactly as before.
        postCmd("select", { cue_id: uiState.selection.anchor });
        if (cue.type === "obs") store.refreshObsEnv();
        draw(store.getState());
      }}>
      <td class="cue-status">${rowMarkers(
        { playhead: isPlayhead, live, broken: st.broken.has(cue.id), armed: cue.armed })
        .map((m) => html`<span key=${m} class=${"st st-" + m}
          title=${S[STATUS_TITLE[m]]}
          dangerouslySetInnerHTML=${{ __html: icon(m, 12) }}></span>`)}</td>
      <td class="cue-icon" data-icon=${iconKey} title=${typeLabel(S, cue.type)}
        dangerouslySetInnerHTML=${{ __html: ICONS[iconKey] || ICONS.unknown }}></td>
      <${EditCell} cue=${cue} field="number" start=${cue.number}
        onCommit=${(v) => commitCue({ number: v })}
        display=${html`
          <span class="indent" style=${`width:${depth * 16}px`}></span>
          ${isGroup ? html`<span class="group-toggle" title=${S.toggle_group}
              ...${pressable(() => store.toggleCollapsed(cue.id))}
              aria-expanded=${String(!collapsed)} aria-label=${S.toggle_group}
              onClick=${(e) => { e.stopPropagation(); store.toggleCollapsed(cue.id); }}
              dangerouslySetInnerHTML=${{
                __html: icon(collapsed ? "collapsed" : "expanded", 12) }}></span>` : null}
          ${cue.number}
          ${showBar(cue, st) ? html`<div
              class=${"seektrack" + (seekable(cue, st) ? "" : " loop")}
              onPointerDown=${seekable(cue, st) ? onSeekDown : null}>
              <div class="progress" style=${`width:${seekPct(cue, st)}%`}></div>
            </div>` : null}`} />
      <${EditCell} cue=${cue} field="name" start=${cue.name}
        onCommit=${(v) => commitCue({ name: v })}
        display=${html`${cue.name}`} />
      <${EditCell} cue=${cue} field="pre_wait_ms" start=${formatMs(cue.pre_wait_ms)}
        onCommit=${commitTime("pre_wait_ms")} display=${formatMs(cue.pre_wait_ms)} />
      <${EditCell} cue=${cue} field="duration_ms"
        start=${formatMs(cue.duration_ms != null ? cue.duration_ms : st.durations[cue.id])}
        onCommit=${(v) => {
          const ms = parseTime(v);
          const patch = { ...cue };
          if (ms != null) patch.duration_ms = ms; else delete patch.duration_ms;
          postCmd("edit_cue", { cue: patch });
        }}
        display=${formatMs(st.durations[cue.id])} />
      <${EditCell} cue=${cue} field="post_wait_ms" start=${formatMs(cue.post_wait_ms)}
        onCommit=${commitTime("post_wait_ms")} display=${formatMs(cue.post_wait_ms)} />
      <${NextActionCell} cue=${cue} commitCue=${commitCue} />
      <td class="target">${cue.type === "control"
        ? (() => {   // control targets a cue: show its number/name, not the raw id
            const t = cue.target ? findCue(st.show, cue.target) : null;
            return t ? "→ " + t.number + " · " + (t.name || typeLabel(S, t.type)) : "";
          })()
        : cue.type === "obs"
        ? obsTargetLabel(cue)   // compound target lives in params, not cue.target
        : targetSpans(cue.target || "")}</td>
      <td class="actions">
        ${!live
          ? html`<button title=${S.play}
              onClick=${(e) => { e.stopPropagation(); postCmd("play_cue", { cue_id: cue.id }); }}
              dangerouslySetInnerHTML=${{ __html: icon("play") }}></button>`
          : live.paused
            ? html`<button class="paused-on" title=${S.resume}
                onClick=${(e) => { e.stopPropagation(); postCmd("resume_cue", { cue_id: cue.id }); }}
                dangerouslySetInnerHTML=${{ __html: icon("play") }}></button>`
            : html`<button title=${S.pause}
                onClick=${(e) => { e.stopPropagation(); postCmd("pause_cue", { cue_id: cue.id }); }}
                dangerouslySetInnerHTML=${{ __html: icon("pause") }}></button>`}
        <button title=${S.stop} disabled=${!live}
          onClick=${(e) => { e.stopPropagation(); postCmd("stop_cue", { cue_id: cue.id }); }}
          dangerouslySetInnerHTML=${{ __html: icon("stop") }}></button>
      </td>
    </tr>
    ${isGroup && !collapsed
      ? cue.children.map((ch) => html`<${CueRow} cue=${ch} st=${st} depth=${depth + 1} />`)
      : null}`;
}

function CueList({ st }) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  if (!list) return html`<div class="cuelist">
    <${Toolbar} st=${st} />
    <div class="empty">
      <div>${S.no_show}</div>
      <button onClick=${() => openShow()}>${S.open_show}</button>
    </div></div>`;
  return html`<div class="cuelist"><${Toolbar} st=${st} /><table>
    <thead><tr>
      <th></th>
      <th></th>
      <th>${S.col_number}</th><th>${S.col_name}</th>
      <th>${S.col_prewait}</th><th>${S.col_duration}</th>
      <th>${S.col_postwait}</th><th>${S.col_next}</th>
      <th>${S.col_target}</th><th></th>
    </tr></thead>
    <tbody>${list.cues.map((c) => html`<${CueRow} cue=${c} st=${st} depth=${0} />`)}</tbody>
  </table></div>`;
}

function Notice({ st }) {
  if (!st.notice) return null;
  const { message, severity } = st.notice;
  return html`<div class=${"notice" + (severity === "error" ? " error" : "")}
      role=${severity === "error" ? "alert" : "status"}>
    <span class="notice-text">${message}</span>
    ${severity === "error"
      ? html`<button class="notice-dismiss" title=${S.dismiss}
          onClick=${() => store.dismissNotice()}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>`
      : null}
  </div>`;
}

// What the row highlight says to the eye. Kept mounted and separate from the
// table: a live region announces changes to its text, not its arrival.
function StandbyStatus({ st }) {
  const id = st.playheads && st.playheads[st.activeListId];
  const cue = id && st.show ? findCue(st.show, id) : null;
  const n = selectedIds(st).length;
  return html`<div class="sr-only" role="status">${cue
    ? fill(S.sr_standby, { cue: [cue.number, cue.name || typeLabel(S, cue.type)].join(" ") })
      + (n > 1 ? ". " + fill(S.insp_multi, { n }) : "") : ""}</div>`;
}

// A panel border: dragged with the pointer, or moved with the arrows along the
// axis it separates. All three grow towards the start of that axis.
function Divider({ axis, label, value, onDown, onStep }) {
  return html`<div class=${axis === "y" ? "row-divider" : "col-divider"} role="separator"
    tabIndex="0" aria-orientation=${axis === "y" ? "horizontal" : "vertical"}
    aria-label=${label} aria-valuenow=${value} onPointerDown=${onDown}
    onKeyDown=${(e) => {
      const dir = arrowStep(e.key, axis);
      if (dir === null) return;
      e.preventDefault();
      e.stopPropagation();   // the document handler moves the playhead on arrows
      onStep(value - dir * 16);
    }}></div>`;
}

function onBottomResizeDown(e) {
  e.preventDefault();
  const startY = e.clientY, startH = uiState.layout.bottomHeight;
  const move = (ev) => setLayout({ bottomHeight: clampBottomHeight(startH + (startY - ev.clientY)) }, false);
  const up = () => {
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  };
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

// Registry order, filtered by slot. Read at render time on purpose: the set
// changes whenever a plugin is activated or deactivated, here or elsewhere.
function pluginViewsFor(slot) {
  return pluginHost.contributions("view").filter((c) => c.value.slot === slot);
}

function BottomPanel({ st }) {
  const canTimeline = timelineAvailable(st);
  const canWaveform = waveformAvailable(st);
  const canWarp = warpAvailable(st);
  const pluginViews = pluginViewsFor("bottom");
  const ids = bottomTabIds({ timeline: canTimeline, waveform: canWaveform, warp: canWarp },
                           pluginViews.map((c) => c.key));
  const tab = resolveBottomTab(uiState.bottomTab, ids);
  const pv = pluginViews.find((c) => c.key === tab);
  const abSel = (uiState.abEdit && !uiState.layout.buttonsHidden) ? uiState.abSelected : null;
  return html`
    <${Divider} axis="y" label=${S.resize_bottom} value=${uiState.layout.bottomHeight}
      onDown=${onBottomResizeDown}
      onStep=${(v) => setLayout({ bottomHeight: clampBottomHeight(v) }, true)} />
    <div class="bottom-panel">
      <div class="bottom-tabs" role="tablist" aria-label=${S.toggle_bottom}>
        <button role="tab" aria-selected=${String(tab === "inspector")}
          class=${tab === "inspector" ? "active" : ""}
          onClick=${() => setBottomTab("inspector")}>${S.tab_inspector}</button>
        ${canTimeline ? html`<button role="tab" aria-selected=${String(tab === "timeline")}
          class=${tab === "timeline" ? "active" : ""}
          onClick=${() => setBottomTab("timeline")}>${S.tab_timeline}</button>` : null}
        ${canWaveform ? html`<button role="tab" aria-selected=${String(tab === "waveform")}
          class=${tab === "waveform" ? "active" : ""}
          onClick=${() => setBottomTab("waveform")}>${S.tab_waveform}</button>` : null}
        ${canWarp ? html`<button role="tab" aria-selected=${String(tab === "warp")}
          class=${tab === "warp" ? "active" : ""}
          onClick=${() => setBottomTab("warp")}>${S.tab_warp}</button>` : null}
        ${pluginViews.map((c) => html`<button key=${c.key}
          role="tab" aria-selected=${String(tab === c.key)}
          class=${tab === c.key ? "active" : ""} title=${c.value.label || c.localId}
          onClick=${() => setBottomTab(c.key)}>${c.value.label || c.localId}</button>`)}
      </div>
      ${pv
        ? html`<${PluginView} contribution=${pv} st=${st} onError=${reportPluginError} />`
        : tab === "timeline"
        ? html`<${TimelinePanel} st=${st} zoom=${uiState.zoom} setZoom=${setZoom} />`
        : tab === "waveform"
        ? html`<${WaveformPanel} st=${st} stereo=${uiState.layout.waveformStereo}
            onToggleStereo=${toggleWaveformStereo}
            view=${uiState.waveformView} setView=${setWaveformView}
            envMode=${uiState.waveformEnvMode} envLane=${uiState.waveformEnvLane}
            setEnvLane=${setWaveformEnvLane}
            envLive=${uiState.envLive} setEnvLive=${setEnvLive} />`
        : tab === "warp"
        ? html`<${WarpPanel} st=${st} preview=${uiState.warpPreview} setPreview=${setWarpPreview}
            previewState=${uiState.previewState} />`
        : html`<${Inspector} st=${st} store=${store} abSelected=${abSel}
            selectedIds=${selectedIds(st)}
            sections=${uiState.layout.inspectorSections}
            onToggleSection=${(id, isOpen) => setLayout(
              { inspectorSections: { ...uiState.layout.inspectorSections, [id]: isOpen } }, true)} />`}
    </div>`;
}

function onButtonsResizeDown(e) {
  e.preventDefault();
  const startX = e.clientX, startW = uiState.layout.buttonsWidth;
  // Divider sits on the LEFT edge of the buttons column (same as the inspector),
  // so dragging left must GROW it: startX - clientX, not clientX - startX.
  const move = (ev) => setLayout({ buttonsWidth: clampButtonsWidth(startW + (startX - ev.clientX)) }, false);
  const up = () => {
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  };
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

function onSidebarResizeDown(e) {
  e.preventDefault();
  const startX = e.clientX, startW = uiState.layout.sidebarWidth;
  // Divider sits on the LEFT edge of the sidebar, so dragging left GROWS it.
  const move = (ev) => setLayout({ sidebarWidth: clampSidebarWidth(startW + (startX - ev.clientX)) }, false);
  const up = () => {
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  };
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

function App({ st }) {
  const L = uiState.layout;
  return html`<div class="app" style=${`--bottom-h:${L.bottomHeight}px;--buttons-w:${L.buttonsWidth}px;--sidebar-w:${L.sidebarWidth}px`}>
    <${Transport} st=${st} />
    <div class="main-row">
      <${CueList} st=${st} />
      ${L.buttonsHidden ? null : html`
        <${Divider} axis="x" label=${S.resize_buttons} value=${L.buttonsWidth}
          onDown=${onButtonsResizeDown}
          onStep=${(v) => setLayout({ buttonsWidth: clampButtonsWidth(v) }, true)} />
        <div class="buttons-col">
          <${ActionButtonsPanel} st=${st} ui=${uiState} setUi=${setUi} />
        </div>`}
      ${L.sidebarHidden ? null : html`
        <${Divider} axis="x" label=${S.resize_sidebar} value=${L.sidebarWidth}
          onDown=${onSidebarResizeDown}
          onStep=${(v) => setLayout({ sidebarWidth: clampSidebarWidth(v) }, true)} />
        <div class="sidebar-col">
          <${Sidebar} st=${st} tab=${uiState.sidebarTab} setTab=${setSidebarTab}
            editingListId=${uiState.editingListId} setEditingListId=${setEditingListId}
            editingSetId=${uiState.editingSetId} setEditingSetId=${setEditingSetId}
            onClearLog=${() => store.clearLog()}
            pluginViews=${pluginViewsFor("sidebar")} onPluginError=${reportPluginError} />
        </div>`}
    </div>
    ${uiState.layout.bottomHidden ? null : html`<${BottomPanel} st=${st} />`}
    <${ConfirmModal} st=${st} />
    <${RenumberModal} />
    ${uiState.settingsOpen ? html`<${SettingsDialog} st=${st}
      section=${uiState.settingsSection} setSection=${setSettingsSection}
      onClose=${() => setSettingsOpen(false)}
      ports=${uiState.midiPorts || []}
      learningId=${uiState.learningId} onLearn=${startLearn}
      lanUrls=${LAN_URLS} isLocal=${IS_LOCAL}
      netCopied=${uiState.netCopied} netPortMsg=${uiState.netPortMsg}
      onCopyUrl=${copyUrl} onSavePort=${saveNetworkPort}
      oscPortMsg=${uiState.oscPortMsg} onSaveOscPort=${saveOscPort}
      onSaveSettings=${saveSettings}
      pluginEntries=${pluginHost.list()} pluginActiveIds=${pluginHost.active()}
      pluginSafeMode=${SAFE_MODE}
      onTogglePlugin=${setPluginEnabled} onReloadPlugin=${reloadPlugin}
      pluginViews=${pluginViewsFor("settings")}
      pluginSections=${pluginViewsFor("settings").map(
        (c) => ({ id: c.key, label: c.value.label || c.localId }))}
      onPluginError=${reportPluginError} />` : null}
    <${StandbyStatus} st=${st} />
    <${Notice} st=${st} />
  </div>`;
}

// Error boundary: a render that throws mid-commit leaves Preact's vdom out of
// sync with the DOM, and every later draw paints wrong or re-throws until the
// page reloads. On failure, tear the root down and remount from scratch.
function draw(st) {
  const wfSel = st.playheads ? st.playheads[st.activeListId] : null;
  if (wfSel !== uiState.wfSelId) { uiState.wfSelId = wfSel; uiState.waveformView = null; uiState.envLive = null; }
  const root = document.getElementById("root");
  try {
    render(html`<${App} st=${st} />`, root);
  } catch (e) {
    console.error("draw failed; remounting", e);
    try { render(null, root); } catch (_) { /* vdom already inconsistent */ }
    root.replaceChildren();
    render(html`<${App} st=${st} />`, root);
  }
}

function currentFlatCues(st) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  if (!list) return [];
  const out = [];
  const walk = (cues) => cues.forEach((c) => {
    out.push(c);
    if (c.group_mode !== "none" && !st.collapsed.has(c.id)) walk(c.children);
  });
  walk(list.cues);
  return out;
}

// Ids of the active list in visible order: what the range gesture walks.
// Collapsed groups hide their children here, on purpose: a range follows what
// is on screen.
function visibleIds(st) { return currentFlatCues(st).map((c) => c.id); }

// Every id in the active list, collapsed or not. reconcile() must use THIS and
// never visibleIds: a cue selected and then hidden by collapsing its group is
// still in the show, and intersecting against the visible ones would drop it
// from the set on the next resync, silently.
function allCueIds(st) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  const out = [];
  const walk = (cues) => cues.forEach((c) => { out.push(c.id); walk(c.children || []); });
  if (list) walk(list.cues);
  return out;
}

// The set the plural commands are given: normalised, so a group never travels
// next to its own children.
function selectedIds(st) {
  const kids = (id) => {
    const cue = st.show ? findCue(st.show, id) : null;
    const out = [];
    const walk = (cs) => cs.forEach((c) => { out.push(c.id); walk(c.children || []); });
    if (cue) walk(cue.children || []);
    return out;
  };
  return normalize(uiState.selection, kids).ids;
}

document.addEventListener("keydown", (e) => {
  // "ignore" covers text fields and any open dialog; "activate" leaves Space
  // and Enter to the focused control instead of firing the global action.
  if (classifyKey({ key: e.key, tag: e.target.tagName, modalOpen: anyModalOpen() }) !== "global") return;
  if (e.repeat) return;
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyZ") {
    e.preventDefault();
    postCmd(e.shiftKey ? "redo" : "undo");
    return;
  }
  // Behind the classifyKey gate above on purpose: inside a text field these
  // must stay the browser's own copy and paste. Ctrl+D needs preventDefault or
  // the browser opens its bookmark dialog over the panel.
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyC") { e.preventDefault(); copyCues(); return; }
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyX") { e.preventDefault(); cutCues(); return; }
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyV") { e.preventDefault(); pasteCues(); return; }
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyD") { e.preventDefault(); duplicateCues(); return; }
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyA") {
    // Without preventDefault the browser also selects the page text.
    e.preventDefault();
    const st = store.getState();
    const ids = visibleIds(st);
    if (ids.length) {
      const keep = ids.includes(uiState.selection.anchor);
      uiState.selection = { anchor: keep ? uiState.selection.anchor : ids[0], ids };
      postCmd("select", { cue_id: uiState.selection.anchor });
      draw(st);
    }
    return;
  }
  if (e.code === "Delete") {
    const st = store.getState();
    const ids = selectedIds(st);
    if (ids.length) deleteCues(st, ids);   // same confirm-if-playing path as the toolbar
    return;
  }
  // Action Buttons local keys: fire on the active page whenever the app is
  // focused (Play mode, panel visible). Single-char keys only; Space/Escape and
  // the special keys above stay reserved (they return before reaching here).
  if (!e.ctrlKey && !e.metaKey && !e.altKey && e.key && e.key.length === 1
      && !uiState.abEdit && !uiState.layout.buttonsHidden) {
    const st = store.getState();
    if (st.show) {
      const set = activeSet(st.show, st.activeSetId);
      if (!set) return;
      const page = Math.min(uiState.abPage || 0, (set.pages || 1) - 1);
      const slot = (set.layout || []).find((s) => s.page === page && s.key === e.key);
      if (slot) {
        const cue = resolveButtonCue(st.show, slot);
        if (cue) { e.preventDefault(); postCmd("play_cue", { cue_id: cue.id }); return; }
      }
    }
  }
  if (e.code === "Space") { e.preventDefault(); postCmd("go"); }
  else if (e.code === "Escape") { postCmd("panic"); }
  else if (e.code === "ArrowDown" || e.code === "ArrowUp") {
    e.preventDefault();
    const st = store.getState();
    const flat = currentFlatCues(st);
    // Without shift the step walks from the playhead. With shift it walks from
    // the moving end of the range instead: the anchor stays put by design, so
    // stepping from it would redraw the same two-cue range on every press.
    const from = (e.shiftKey && movingEnd(uiState.selection))
      || st.playheads[st.activeListId];
    const cur = flat.findIndex((c) => c.id === from);
    const next = e.code === "ArrowDown" ? Math.min(cur + 1, flat.length - 1)
                                        : Math.max(cur - 1, 0);
    if (flat[next] && next !== cur) {
      if (e.shiftKey) {
        // With shift the anchor stays put, so the select that goes to the host
        // repeats it: the playhead holds the fixed end of the range.
        uiState.selection = selectRange(uiState.selection, visibleIds(st), flat[next].id);
        draw(st);
      } else {
        uiState.selection = selectOne(uiState.selection, flat[next].id);
      }
      postCmd("select", { cue_id: e.shiftKey ? uiState.selection.anchor : flat[next].id });
    }
  }
});

// Resync cycle (spec order): (1) SSE connected, (2) snapshot, (3) replay the
// events that arrived in between. Events between snapshot-compose (engine
// thread) and snapshot-apply are buffered so they are never clobbered.
let pendingEvents = null;   // non-null while a snapshot fetch is in flight

async function resync() {
  pendingEvents = [];
  // Asked on every (re)connect, not once at boot: a reconnect can be a restarted
  // OBS, and what the host could not do this time is not what it could not do
  // the last time.
  store.refreshHostStatus();
  try {
    const snap = await fetchSnapshot();
    store.applySnapshot(snap);
    for (const ev of pendingEvents) store.applyEvent(ev);   // spec step (3)
    // The snapshot is the only news of what still exists: show_edited carries
    // no id, so there is no delta to apply.
    const st = store.getState();
    uiState.selection = reconcile(uiState.selection, allCueIds(st));
    if (uiState.selection.ids.length === 0) {
      const ph = st.playheads[st.activeListId];
      if (ph) uiState.selection = selectOne(uiState.selection, ph);
    }
    // A paste selects what it just made, but only now: doing it before this
    // resync would hand the ids to a reconciliation that cannot see them yet.
    if (pendingSelect) {
      const alive = pendingSelect.filter((id) => allCueIds(st).includes(id));
      if (alive.length) {
        uiState.selection = { anchor: alive[0], ids: alive };
        postCmd("select", { cue_id: alive[0] });
      }
      pendingSelect = null;
    }
    store.setConnected(true);
  } catch (e) {
    console.error("snapshot failed", e);
  } finally {
    pendingEvents = null;
  }
}

function onEvent(ev) {
  if (ev.type === "plugin_event") {
    pluginHost.dispatchPluginEvent(ev);
    return;   // deliberately before the store: see dispatchPluginEvent
  }
  store.appendLog(ev);   // before the early returns below: those two types are
                         // exactly what applyEvent never gets to see.
  if (ev.type === "playhead_moved") {
    uiState.selection = onPlayheadMoved(uiState.selection, ev.cue_id, ev.cause);
  }
  if (ev.type === "active_list_changed" || ev.type === "show_loaded") {
    uiState.selection = emptySelection();
  }
  if (ev.type === "plugins_changed") {
    // The enabled list belongs to the machine, so this can come from another
    // panel -- or from this one, which then re-syncs over a state that is
    // already right. pluginsToSync makes that a no-op.
    //
    // The draw() is not redundant: applyEvent ends in `default: return`, so an
    // event type it does not know never calls notify(). Without it the tab
    // would appear or vanish on the next repaint caused by something else,
    // which in a quiet room may never come.
    refreshPlugins()
      .then(() => pluginHost.syncEnabled())
      .then(() => draw(store.getState()));
  }
  if (ev.type === "show_loaded" || ev.type === "show_edited") { resync(); }
  else if (pendingEvents) { pendingEvents.push(ev); }
  else { store.applyEvent(ev); }
  // Plugins see every event, including the two the store never applies, and
  // including those buffered during a resync: a monitoring plugin that misses
  // events while the show reloads is a monitor with holes.
  pluginHost.dispatchEvent(ev);
}

async function boot() {
  S = await loadStrings();
  setInspectorStrings(S);
  // edit_cues is all-or-nothing: a stale id from the other panel would
  // otherwise drop the whole edit without a word.
  setInspectorNotifier((msg, sev) => store.setNotice(msg, sev));
  // Same reason for the six Settings editors: their commands used to be posted
  // and forgotten, so a rejection looked like nothing having happened.
  setCmdNoticer((msg, sev) => store.setNotice(msg, sev));
  setBusStrings(S);
  setOscStrings(S);
  setHttpStrings(S);
  setMidiStrings(S);
  setFeedbackStrings(S);
  setTriggerStrings(S);
  setTimelineStrings(S);
  setABStrings(S);
  setSidebarStrings(S);
  setWarpStrings(S);
  setWaveformStrings(S);
  setSettingsStrings(S);
  setPluginApiStrings(S);
  setPluginViewStrings(S);
  setPluginsScreenStrings(S);
  try { store.setDescriptors(await getDescriptors()); } catch (e) { console.error(e); }
  store.refreshObsEnv();   // obs cue inspector dropdowns; refreshed on selecting an obs cue
  getMidiPorts().then((j) => { uiState.midiPorts = j.ports || []; draw(store.getState()); }).catch(() => {});

  uiState.layout = parseLayout(localStorage.getItem(LAYOUT_KEY));
  setDropdownRedraw(() => draw(store.getState()));
  setWaveformRedraw(() => draw(store.getState()));
  store.subscribe(draw);
  draw(store.getState());
  // A tab restored across an OBS restart never reaches the event stream: the
  // token died with the previous bridge, so the boot requests are rejected and
  // refreshPlugins throws right below. Ask once here, before that, or the panel
  // sits on the initial "Reconnecting…" naming a cause that is not the one.
  if (await classifyDisconnect(authCheck) === STALE_TOKEN) store.setStaleToken(true);
  // After the first draw (a view needs a mounted panel) and before the event
  // stream (a handler registered in activate must not miss the first events).
  await refreshPlugins();
  await pluginHost.syncEnabled();
  draw(store.getState());
  connectEvents(
    onEvent,
    () => resync(),                       // onOpen: initial connect AND reconnect
    async () => {                         // onError: EventSource retries alone
      store.setConnected(false);
      // Asked once per drop, not per retry: a stale token never un-stales, and
      // the retries keep coming every few seconds for as long as the tab lives.
      if (store.getState().staleToken) return;
      if (await classifyDisconnect(authCheck) === STALE_TOKEN)
        store.setStaleToken(true);
    });
}
boot();

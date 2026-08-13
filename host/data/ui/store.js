// SPDX-License-Identifier: GPL-3.0
// Single store: snapshot + events applied on top. No show logic here — the
// core is the single source of truth; this only mirrors it.
import { getObsEnvironment, getHostStatus } from "/api.js";
import { logEntry, pushLog } from "/log_buffer.mjs";

export function createStore() {
  let noticeTimer = null;
  let logSeq = 0;   // render key: the buffer drops entries from the front
  let state = {
    connected: false,
    staleToken: false,        // this tab predates an OBS restart: reload, do not wait
    show: null,               // show-file schema (lists[].cues[] tree)
    playheads: {},            // list_id -> cue_id
    activeListId: "",
    activeSetId: "",
    live: {},                 // cue_id -> { state, paused, progress, position }
    armed: null,              // Load to Time: { cueId, positionMs } or null
    broken: new Set(),
    transportPaused: false,
    durations: {},            // cue_id -> ms
    naturalDurations: {},     // cue_id -> ms, intrinsic length (resize cap)
    collapsed: new Set(),     // UI-only: collapsed group ids
    modified: false,
    showPath: "",             // session path; transport derives the show name from it
    undoLabel: null,
    redoLabel: null,
    busLevels: {},            // bus_id -> { volume, mute } (live mirror)
    descriptors: {},          // type_id -> descriptor (fetched once at boot)
    obsEnv: {},               // obs cue: current OBS scenes/sources/filters/hotkeys (edit-time)
    hostStatus: {},           // what the host could not do at startup (osc_input)
    confirm: null,            // { message, action, saveButton? } for guarded commands
    notice: null,             // { message, severity }: info self-clears, error waits
    log: [],                  // client-only ring buffer of engine events (Log tab)
  };
  const subs = new Set();
  const notify = () => subs.forEach((fn) => fn(state));

  return {
    getState: () => state,
    subscribe(fn) { subs.add(fn); return () => subs.delete(fn); },
    // A stream that opens again clears the stale flag: the token is good after all.
    setConnected(c) {
      state = { ...state, connected: c, staleToken: c ? false : state.staleToken };
      notify();
    },
    setStaleToken(s) { state = { ...state, staleToken: s }; notify(); },
    setDescriptors(d) { state = { ...state, descriptors: d }; notify(); },
    setObsEnv(e) { state = { ...state, obsEnv: e }; notify(); },
    async refreshObsEnv() {
      try { this.setObsEnv(await getObsEnvironment()); }
      catch (e) { /* offline / OBS not ready: keep the last snapshot */ }
    },
    setHostStatus(s) { state = { ...state, hostStatus: s || {} }; notify(); },
    async refreshHostStatus() {
      try { this.setHostStatus(await getHostStatus()); }
      catch (e) { /* bridge not answering: the connection banner covers that */ }
    },
    setConfirm(c) { state = { ...state, confirm: c }; notify(); },
    setNotice(message, severity = "info") {
      state = { ...state, notice: { message, severity } }; notify();
      clearTimeout(noticeTimer);
      // An error waits to be dismissed. A failure that vanishes after 3 s while
      // the operator is looking at the cue list is the defect this replaces.
      if (severity !== "error")
        noticeTimer = setTimeout(() => { state = { ...state, notice: null }; notify(); }, 3000);
    },
    dismissNotice() {
      clearTimeout(noticeTimer);
      state = { ...state, notice: null }; notify();
    },
    // Fed from app.js onEvent, NOT from applyEvent: applyEvent never sees
    // show_loaded/show_edited, and the events buffered during a resync reach it
    // out of order.
    appendLog(ev) {
      const entry = logEntry(ev, Date.now());
      if (!entry) return;   // high-rate event: no state change, no repaint
      entry.id = ++logSeq;
      state = { ...state, log: pushLog(state.log, entry) }; notify();
    },
    clearLog() { state = { ...state, log: [] }; notify(); },
    toggleCollapsed(id) {
      const collapsed = new Set(state.collapsed);
      collapsed.has(id) ? collapsed.delete(id) : collapsed.add(id);
      state = { ...state, collapsed }; notify();
    },
    applySnapshot(snap) {
      const live = {};
      for (const l of snap.live)
        live[l.cue_id] = { state: l.state, paused: l.paused, vamping: !!l.vamping,
                           loopsDone: l.loops_done || 0,
                           loopsTotal: l.loops_total == null ? 1 : l.loops_total,
                           progress: 0, position: 0 };
      state = {
        ...state,
        show: snap.show,
        playheads: snap.playheads,
        activeListId: snap.active_list_id,
        activeSetId: snap.active_set_id,
        live,
        armed: snap.armed ? { cueId: snap.armed.cue_id, positionMs: snap.armed.position_ms } : null,
        broken: new Set(snap.broken),
        transportPaused: snap.transport_paused,
        durations: snap.durations,
        naturalDurations: snap.natural_durations || {},
        modified: snap.modified,
        showPath: snap.show_path || "",
        undoLabel: snap.undo_label,
        redoLabel: snap.redo_label,
        busLevels: snap.bus_levels || {},   // current NATIVE levels (persisted ones go stale)
      };
      notify();
    },
    applyEvent(ev) {
      const live = { ...state.live };
      const broken = state.broken;
      switch (ev.type) {
        case "cue_started":
          live[ev.cue_id] = { state: "running", paused: false, progress: 0 };
          break;
        case "cue_stopped":
        case "cue_finished":
          delete live[ev.cue_id];
          break;
        case "cue_progress":
          // Creates the entry if absent: events are absolute states, so a
          // missed cue_started self-heals on the next progress tick. position is
          // the elapsed ms (drives the timeline playhead even when open-ended).
          live[ev.cue_id] = { state: "running", paused: false,
                              ...(live[ev.cue_id] || {}),
                              progress: ev.progress, position: ev.position,
                              mediaPos: ev.media_pos == null ? ev.position : ev.media_pos,
                              loopsDone: ev.loops_done || 0,
                              loopsTotal: ev.loops_total == null ? 1 : ev.loops_total };
          break;
        case "cue_paused":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], paused: true };
          break;
        case "cue_resumed":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], paused: false };
          break;
        case "cue_devamped":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], vamping: false };
          break;
        case "cue_broken": {
          const b = new Set(broken); b.add(ev.cue_id);
          state = { ...state, broken: b }; notify(); return;
        }
        case "cue_error":
          // Transient error (e.g. an async HTTP failure whose cue already
          // finished). Surfaced as a sticky toast; does not mark the cue broken.
          this.setNotice(ev.message, "error");
          return;
        case "playhead_moved": {
          const playheads = { ...state.playheads, [ev.list_id]: ev.cue_id };
          state = { ...state, playheads }; notify(); return;
        }
        case "active_list_changed":
          state = { ...state, activeListId: ev.list_id }; notify(); return;
        case "active_set_changed":
          state = { ...state, activeSetId: ev.set_id }; notify(); return;
        case "cue_armed":
          // Load to Time armed (or cleared, when cue_id is empty).
          state = { ...state,
                    armed: ev.cue_id ? { cueId: ev.cue_id, positionMs: ev.position } : null };
          notify(); return;
        case "transport_paused": state = { ...state, transportPaused: true }; notify(); return;
        case "transport_resumed": state = { ...state, transportPaused: false }; notify(); return;
        case "panic": return;   // cues keep fading; each cue_stopped clears its row

        case "show_modified_changed":
          state = { ...state, modified: ev.modified }; notify(); return;
        case "bus_level": {
          const busLevels = { ...state.busLevels,
                              [ev.bus_id]: { volume: ev.volume, mute: ev.mute } };
          state = { ...state, busLevels }; notify(); return;
        }

        case "show_loaded": return;   // caller refetches the snapshot
        default: return;              // show_edited handled by the app via resync
      }
      state = { ...state, live }; notify();
    },
  };
}

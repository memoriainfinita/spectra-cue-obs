// SPDX-License-Identifier: GPL-3.0
// Single store: snapshot + events applied on top. No show logic here — the
// core is the single source of truth; this only mirrors it.
export function createStore() {
  let state = {
    connected: false,
    show: null,               // show-file schema (lists[].cues[] tree)
    playheads: {},            // list_id -> cue_id
    activeListId: "",
    live: {},                 // cue_id -> { state, paused, progress }
    broken: new Set(),
    transportPaused: false,
    durations: {},            // cue_id -> ms
    collapsed: new Set(),     // UI-only: collapsed group ids
  };
  const subs = new Set();
  const notify = () => subs.forEach((fn) => fn(state));

  return {
    getState: () => state,
    subscribe(fn) { subs.add(fn); return () => subs.delete(fn); },
    setConnected(c) { state = { ...state, connected: c }; notify(); },
    toggleCollapsed(id) {
      const collapsed = new Set(state.collapsed);
      collapsed.has(id) ? collapsed.delete(id) : collapsed.add(id);
      state = { ...state, collapsed }; notify();
    },
    applySnapshot(snap) {
      const live = {};
      for (const l of snap.live) live[l.cue_id] = { state: l.state, paused: l.paused, progress: 0 };
      state = {
        ...state,
        show: snap.show,
        playheads: snap.playheads,
        activeListId: snap.active_list_id,
        live,
        broken: new Set(snap.broken),
        transportPaused: snap.transport_paused,
        durations: snap.durations,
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
          // missed cue_started self-heals on the next progress tick.
          live[ev.cue_id] = { state: "running", paused: false,
                              ...(live[ev.cue_id] || {}), progress: ev.progress };
          break;
        case "cue_paused":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], paused: true };
          break;
        case "cue_resumed":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], paused: false };
          break;
        case "cue_broken": {
          const b = new Set(broken); b.add(ev.cue_id);
          state = { ...state, broken: b }; notify(); return;
        }
        case "playhead_moved": {
          const playheads = { ...state.playheads, [ev.list_id]: ev.cue_id };
          state = { ...state, playheads }; notify(); return;
        }
        case "transport_paused": state = { ...state, transportPaused: true }; notify(); return;
        case "transport_resumed": state = { ...state, transportPaused: false }; notify(); return;
        case "panic": return;   // cues keep fading; each cue_stopped clears its row

        case "show_loaded": return;   // caller refetches the snapshot
        default: return;              // show_edited etc.: 3b
      }
      state = { ...state, live }; notify();
    },
  };
}

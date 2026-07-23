// SPDX-License-Identifier: GPL-3.0
// Pure resolution of obs_* field options from an obs_environment snapshot.
// No Preact, no DOM. depends_on chains scene -> source -> filter; mute/unmute
// have no scene, so an obs_source with no chosen scene lists audio_sources.

function sourcesForScene(env, scene) {
  if (scene && env.scene_sources && env.scene_sources[scene])
    return env.scene_sources[scene];
  return [];
}

export function obsOptions(env, prop, cue) {
  const e = env || {};
  const params = (cue && cue.params) || {};
  const list = (arr) => (arr || []).map((v) => ({ value: v, label: v }));
  switch (prop.kind) {
    case "obs_scene":
      return list(e.scenes);
    case "obs_source": {
      const action = params.action;
      // audio actions ignore the scene and list every audio source.
      if (action === "mute" || action === "unmute") return list(e.audio_sources);
      return list(sourcesForScene(e, params[prop.extra && prop.extra.depends_on]));
    }
    case "obs_filter": {
      const src = params[prop.extra && prop.extra.depends_on];
      return list((e.source_filters || {})[src]);
    }
    case "obs_hotkey":
      return (e.hotkeys || []).map((h) => ({ value: h.name, label: h.description || h.name }));
    default:
      return [];
  }
}

export function stalePresent(env, prop, cue) {
  const key = prop.kind === "obs_hotkey" ? "hotkey"
    : prop.kind === "obs_scene" ? "scene"
    : prop.kind === "obs_filter" ? "filter" : "source";
  const cur = ((cue && cue.params) || {})[key];
  if (cur == null || cur === "") return false;
  return !obsOptions(env, prop, cue).some((o) => o.value === cur);
}

// Compact label for the cuelist Target column (a compound obs target is not a
// single cue.target string). Empty for actions without a target.
export function obsTargetLabel(cue) {
  const p = (cue && cue.params) || {};
  const scene = p.scene || "(current)";
  switch (p.action) {
    case "set_scene":
    case "transition":
      return p.scene || "";
    case "show_source":
    case "hide_source":
      return p.source ? `${p.source} @ ${scene}` : "";
    case "mute":
    case "unmute":
      return p.source || "";
    case "enable_filter":
    case "disable_filter":
      return p.filter && p.source ? `${p.filter} on ${p.source}` : "";
    case "trigger_hotkey":
      return p.hotkey || "";
    default:
      return "";  // rec/stream start/stop have no target
  }
}

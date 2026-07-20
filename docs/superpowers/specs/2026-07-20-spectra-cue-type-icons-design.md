# Cue-Type Icons — Design

Date: 2026-07-20. Implements the "iconos por tipo de cue" TODO (requested session 46,
state.md). Adds an icon column to the cue list so each cue's type reads at a glance.

## Scope

In: a leftmost icon column in the cue list, one monochrome icon per row keyed to the cue's
base type. Five icons: audio, video, image, control, group. UI-only — no C++, no bridge
changes.

Out (deferred to their own work):

1. Subtype icons (group mode: timeline / playlist / start_first_*; control action:
   fade / start / stop / pause / resume). Base type only.
2. Per-type color. Icons are monochrome.
3. Real per-cue-type icons contributed by third-party plugins. That needs the `CueType` C++
   contract to carry an icon and the security question of injecting third-party SVG into the
   CEF — API-of-extensibility territory (`diseno.md` §7, the "ejes de extensibilidad" TODO).
   This design leaves a cheap hook for it (see Future-proofing) but does not open that API.

## Decisions (from brainstorming, user-approved)

- **Base type only, 5 icons.** Every cue shows the icon of its own type, including children
  nested inside a group (a group shows the group icon; its audio child shows the audio icon).
- **Monochrome, `currentColor`.** The icon is shape only; it inherits the row's text color.
  The per-cue tint (`cue.color`, already configurable) stays the only color system — a
  per-type color would compete with it.
- **Own dedicated column, leftmost, QLab-style.** Not embedded in the name cell. The column
  is fixed and **does not indent** with hierarchy; nesting keeps reading from the number cell
  (its existing `span.indent` + collapse caret). So the icon sits in a constant left column
  while number/name shift with depth.
- **Inline SVG, Lucide (ISC).** Paths embedded in a JS module. No dependency, no CDN, no new
  bridge route. Only the ~5 paths used are copied in.

## Type → icon mapping

Pure logic. Group is detected the same way the row already does it
(`app.js:369`, `cue.group_mode !== "none"`), not by `cue.type`:

```
iconForCue(cue, descriptors):
  1. if descriptors[cue.type]?.icon exists → use it        (future hook, see below)
  2. else if cue.group_mode && cue.group_mode !== "none" → "group"
  3. else map by cue.type: audio | video | image | control
  4. else → "unknown" (generic fallback)
```

`cue.type` is already in the UI snapshot (`inspector.js:305` reads `st.descriptors[cue.type]`;
`inspector.js:77` branches on `cue.type !== "control"`). Nothing new travels from the host.

Chosen Lucide glyphs (simple, monochrome, QLab-like; validated at real size in the smoke):

| Type | Lucide | Rationale |
|------|--------|-----------|
| audio | `audio-lines` | waveform, like QLab's audio cue |
| video | `film` | filmstrip, reads instantly |
| image | `image` | universal |
| control | `sliders-horizontal` | evokes fade/level, the common control-cue use |
| group | `folder` | like QLab's group |
| unknown | `circle` (or `square`) | neutral fallback for unmapped types |

`sliders-horizontal` for control is the least certain; smoke may swap it for `settings` or
`zap`.

## Future-proofing (the cheap hook)

Step 1 of `iconForCue` reads an optional `icon` field off the type descriptor. No descriptor
carries it today, so behavior is unchanged — but the socket is in place: when a cue-type ever
declares its icon (part of the extensibility API, not this design), the UI already honors it
without being touched. A new/unknown type falls through to the generic fallback until then;
nothing breaks. The expensive half — the C++ `CueType` icon field, its serialization, and
whether a plugin ships a name or raw SVG — is explicitly deferred.

## Components / files

- `host/data/ui/cue_icons.mjs` (new, pure module): `iconForCue(cue, descriptors)` returning a
  type key, plus a dictionary of the Lucide SVG strings. Node-testable.
- `host/data/ui/app.js`: a new icon cell in `CueRow` (leftmost, before the number cell) and
  its header in the table. Icon rendered with `title`/`aria-label` = type name for hover
  tooltip.
- `host/data/ui/styles.css`: icon column width and alignment; the icon inherits `currentColor`.

The row's color stripe and hierarchy indent stay where they are (the number cell,
`app.js:408-416`); the icon column is a sibling to their left and untouched by depth.

## Verification

- Node test of `iconForCue`: each base type → its key; group_mode ≠ none → "group" even with a
  base `type`; descriptor `icon` override wins when present; unknown type → fallback.
- CDP probe offline against `dev_server`: icon column present; each type paints its icon; a
  group row shows the group icon and its child shows the child's own-type icon; monochrome
  (inherits text color).
- Deploy + user smoke: icons at real size in the cue list; confirm control glyph choice.

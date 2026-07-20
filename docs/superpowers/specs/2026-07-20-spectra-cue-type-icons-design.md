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
  while number/name shift with depth. The per-cue **color stripe moves to the icon cell** (see
  Components) so it stays the row's left border.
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

Groups carry `cue.type == "group"` but have **no descriptor** (`inspector.js:323` gates on
`!isGroup && desc`), so step 1's `descriptors["group"]?.icon` is `undefined` — the `?.` keeps
it safe and step 2 catches the group by `group_mode`. Step 1 (descriptor override) runs before
group detection on purpose: an explicit per-type icon always wins.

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
  type key, plus a dictionary of the Lucide SVG strings. Each SVG uses `viewBox="0 0 24 24"`,
  `stroke="currentColor"`, `fill="none"` so it renders monochrome and inherits the row's text
  color. Node-testable (the mapping; the SVG dict is data).
- `host/data/ui/app.js`: a new icon `<td>` in `CueRow` as the **first cell**, before the number
  cell, and a matching empty `<th>` prepended to the `<thead>` row (`app.js:474-478`) — no new
  column string, like the trailing `<th></th>`. The **color stripe moves here**: the
  `border-left` currently on the number cell (`app.js:409`) goes on the icon cell so it stays
  the row's left border. Icon rendered with `title`/`aria-label` = type name for hover tooltip.
  Children go through the same `CueRow` recursively (`app.js:461`), so every row gets the icon
  cell automatically; no `colspan` anywhere to reconcile.
- `host/data/ui/styles.css`: icon column width (narrow, fixed) and centering.

The hierarchy indent stays in the number cell (`app.js:408-416`); the icon column is a fixed
sibling to its left, untouched by depth (table columns align across rows automatically).

## Verification

- Node test of `iconForCue`: each base type → its key; group_mode ≠ none → "group" even with a
  base `type`; descriptor `icon` override wins when present; unknown type → fallback.
- CDP probe offline against `dev_server`: icon column present; each type paints its icon; a
  group row shows the group icon and its child shows the child's own-type icon; monochrome
  (inherits text color). Likely needs the `dev_server` SNAPSHOT widened to cover all five
  types plus a group whose child is a different type — verify against the current fixture in
  the plan and extend if it lacks them.
- Deploy + user smoke: icons at real size in the cue list; confirm control glyph choice.

## Gap-check (2026-07-20)

Spec verified against the live cue-list code; five gaps found and fixed inline:

1. **Color stripe placement.** The `border-left` stripe lives on the number cell
   (`app.js:409`). With the icon as the first column it would land between icon and number, not
   at the row edge — moved to the icon cell.
2. **Header cell.** The `<thead>` has 8 `<th>` (`app.js:474-478`); a leftmost empty `<th>` must
   be prepended, no new string.
3. **Monochrome.** SVGs must set `stroke="currentColor"`/`fill="none"`/`viewBox="0 0 24 24"` to
   inherit color; was unstated.
4. **Groups have no descriptor** (`inspector.js:323`); made the `?.` safety and group_mode
   fallback explicit in the mapping.
5. **Probe fixture.** The `dev_server` SNAPSHOT probably needs widening to all five types + a
   mixed-type group; noted in Verification.

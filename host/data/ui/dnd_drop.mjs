// SPDX-License-Identifier: GPL-3.0
// Pure drop-target calculation for cue drag & drop: no Preact, no DOM.

export function findCue(show, id) {
  for (const l of show.lists) {
    const walk = (cues) => {
      for (const c of cues) {
        if (c.id === id) return c;
        const hit = walk(c.children || []);
        if (hit) return hit;
      }
      return null;
    };
    const hit = walk(l.cues);
    if (hit) return hit;
  }
  return null;
}

// { listId, parentId, index } of id, or null.
function locate(show, id) {
  for (const l of show.lists) {
    const walk = (cues, parentId) => {
      for (let i = 0; i < cues.length; i++) {
        if (cues[i].id === id) return { listId: l.id, parentId, index: i };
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

export function isSelfOrDescendant(cue, id) {
  if (!cue) return false;
  if (cue.id === id) return true;
  for (const ch of cue.children || []) if (isSelfOrDescendant(ch, id)) return true;
  return false;
}

// Resolve a visual drop (over a row, in a zone) to an insert location. No move
// guards — used directly by the add-cue palette, and by computeMove underneath.
export function resolveDropTarget(show, overId, zone) {
  const over = locate(show, overId);
  const overCue = findCue(show, overId);
  if (!over || !overCue) return null;
  if (zone === "into") {
    if (!(overCue.group_mode && overCue.group_mode !== "none")) return null;
    return { list_id: over.listId, parent_id: overCue.id, index: (overCue.children || []).length };
  }
  return { list_id: over.listId, parent_id: over.parentId,
           index: zone === "after" ? over.index + 1 : over.index };
}

// Resolve a move: the shared insert location, plus move-only guards (take-then-
// insert off-by-one, self/descendant, no-op).
export function computeMove(show, dragId, overId, zone) {
  const src = locate(show, dragId);
  const dragCue = findCue(show, dragId);
  const target = resolveDropTarget(show, overId, zone);
  if (!src || !dragCue || !target) return null;

  const listId = target.list_id, parentId = target.parent_id;
  let index = target.index;

  // Can't drop a cue into itself or any of its descendants.
  if (isSelfOrDescendant(dragCue, parentId)) return null;
  // take_cue removes the dragged cue first: within the same parent, a target
  // strictly after the source shifts down by one.
  if (listId === src.listId && parentId === src.parentId && index > src.index) index -= 1;
  // No-op: landing back where it started.
  if (listId === src.listId && parentId === src.parentId && index === src.index) return null;

  return { list_id: listId, parent_id: parentId, index };
}

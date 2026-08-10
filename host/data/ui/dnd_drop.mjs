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

// Ids of the sibling array a location points at, or null if it does not exist.
function siblingIds(show, listId, parentId) {
  const list = show.lists.find((l) => l.id === listId);
  if (!list) return null;
  if (!parentId) return list.cues.map((c) => c.id);
  const parent = findCue(show, parentId);
  return parent ? (parent.children || []).map((c) => c.id) : null;
}

// Multi-cue sibling of computeMove. The index is expressed against the tree
// WITHOUT the moved cues, because that is what MoveCuesCommand inserts into:
// counting against the current tree would shift the block by however many of
// the moved cues sat before the target.
export function computeMultiMove(show, ids, overId, zone) {
  if (!ids || ids.length === 0) return null;
  if (ids.includes(overId)) return null;   // dropping the block onto itself
  const target = resolveDropTarget(show, overId, zone);
  if (!target) return null;

  // The destination must not live inside any of the moved cues.
  for (const id of ids) {
    const cue = findCue(show, id);
    if (!cue) return null;
    if (isSelfOrDescendant(cue, target.parent_id)) return null;
    if (isSelfOrDescendant(cue, overId)) return null;
  }

  // Count how many moved cues sit before the target among its siblings.
  let index = target.index;
  for (const id of ids) {
    const loc = locate(show, id);
    if (!loc) continue;
    if (loc.listId === target.list_id && loc.parentId === target.parent_id
        && loc.index < target.index) index -= 1;
  }

  // No-op detection has to compare the resulting order, not indices. Comparing
  // the insert index against the first cue's old index gets a non-contiguous
  // selection wrong: moving c1 and g1 to before c2 computes index 0 and c1 sat
  // at 0, yet the result is a real change.
  const siblings = siblingIds(show, target.list_id, target.parent_id);
  if (siblings) {
    const without = siblings.filter((x) => !ids.includes(x));
    const after = [...without.slice(0, index), ...ids, ...without.slice(index)];
    const same = after.length === siblings.length
      && after.every((x, k) => x === siblings[k]);
    if (same) return null;
  }
  return { list_id: target.list_id, parent_id: target.parent_id, index };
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

// SPDX-License-Identifier: GPL-3.0
// Which dialogs are on screen. The global key handler consults this so that
// shortcuts stay inert while a dialog owns the keyboard; Modal keeps it fed
// from its ref callback (mount pushes, unmount pops).

let stack = [];

export function pushModal(id) {
  if (!stack.includes(id)) stack.push(id);
  return stack.length;
}
export function popModal(id) {
  stack = stack.filter((x) => x !== id);
  return stack.length;
}
export function anyModalOpen() { return stack.length > 0; }
export function topModal() { return stack.length ? stack[stack.length - 1] : null; }
export function resetModals() { stack = []; }

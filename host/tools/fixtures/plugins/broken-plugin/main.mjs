// SPDX-License-Identifier: GPL-3.0
export function activate(ctx) {
  ctx.addCommand({ id: "orphan", label: "Orphan", run: () => {} });
  throw new Error("boom");   // after registering, so the rollback is exercised
}

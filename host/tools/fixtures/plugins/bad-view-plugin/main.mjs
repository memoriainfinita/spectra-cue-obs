// SPDX-License-Identifier: GPL-3.0
// Fixture: the two ways a plugin view can fail. One throws when the host calls
// render, the other returns a component that throws while mounting. They are
// caught by different mechanisms, so both have to be exercised.
export function activate(ctx) {
  const { html } = ctx.ui;
  ctx.addView({ id: "direct", label: "Direct throw", slot: "sidebar",
                render: () => { throw new Error("render exploded"); } });
  const Bomb = () => { throw new Error("mount exploded"); };
  ctx.addView({ id: "child", label: "Child throw", slot: "bottom",
                render: () => html`<${Bomb} />` });
}

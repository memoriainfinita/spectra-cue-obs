// SPDX-License-Identifier: GPL-3.0
// A boundary around one plugin view. Without it a third party's render error
// takes the whole panel down: app.js catches, remounts the same tree, and the
// second render throws outside the try.
//
// Two paths, both real: calling the plugin's render function throws here, in
// this component, and componentDidCatch would not see that -- the boundary is
// looked up above the component that failed. Anything the returned tree throws
// while mounting does reach componentDidCatch. Hence both mechanisms.
//
// No state is kept across activations on purpose: reloading a plugin removes
// and re-adds its contributions, so this component unmounts and comes back
// clean.
import { h, Component } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

export class PluginView extends Component {
  componentDidCatch(err) { this.fail(err); }

  fail(err) {
    const message = (err && err.message) || String(err);
    // Plain field, not only state: the re-render that the catch itself
    // schedules can run before setState is visible, and rendering the failing
    // child again re-enters the same catch -- a loop that hangs the page.
    this.failure = message;
    this.setState({ failed: message });
    // Reporting repaints the whole panel through the Log, and doing that while
    // Preact is still unwinding an errored tree is re-entrant rendering. It is
    // not part of painting, so it waits for the current one to finish.
    if (this.props.onError) {
      const id = this.props.contribution.pluginId;
      queueMicrotask(() => this.props.onError(id, message));
    }
  }

  render() {
    if (this.failure) return notice(this.failure);
    try {
      return this.props.contribution.value.render({ st: this.props.st });
    } catch (e) {
      this.fail(e);
      return notice((e && e.message) || String(e));
    }
  }
}

function notice(why) {
  return html`<div class="plugin-failed">
    <div class="plugin-failed-title">${S.plugin_view_failed}</div>
    <div class="plugin-failed-why">${why}</div>
  </div>`;
}

# Smoke test — Action Buttons

## Setup
- Build the plugin (state.md → Build → Plugin OBS), install to %ProgramData%, relaunch OBS.

## Reference buttons
- [ ] Edit mode: drag an audio cue from the list onto a cell → button appears with number+name.
- [ ] Play mode: click the button → audio plays (to ear); cell shows running + progress.
- [ ] Right-click the button → audio stops.

## Owned actions
- [ ] Edit: create an audio action on an empty cell, set its file in the inspector.
- [ ] The owned action does NOT appear in the cue list.
- [ ] Play: fire it → audio plays. Right-click → stops.
- [ ] Video owned action fires to screen.

## Keys
- [ ] Assign a key to a button in the inspector; focus the panel; press the key → fires.
- [ ] Space/Escape still GO/Panic even with the panel focused.
- [ ] Assigning a key already used elsewhere releases the old binding.

## Grid & pages
- [ ] Change rows/cols; add a page; move buttons across pages.

## Persistence
- [ ] Save show, reopen → all buttons, keys, grid dims, pages restored.
- [ ] Resize/hide the Action Buttons column; restart OBS → column state restored.

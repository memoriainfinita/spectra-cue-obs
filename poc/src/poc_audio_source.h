// SPDX-License-Identifier: GPL-3.0
#pragma once

struct obs_source;
typedef struct obs_source obs_source_t;

// Registers the "spectra_poc_audio" source type: an async audio source fed from
// our own thread with samples we decoded, instead of driving a media source.
void poc_audio_register();

// Starts the clock thread. MUST be called after obs_source_create has returned,
// never from create(): output_audio on a source libobs has not finished
// constructing is a race, and it killed OBS at 6 s, 15 s and not at all across
// three runs of the same build.
void poc_audio_start(obs_source_t* source);

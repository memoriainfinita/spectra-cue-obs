/*
Spectra PoC
Copyright (C) 2026 mykl <2646402+memoriainfinita@users.noreply.github.com>

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QFileDialog>
#include <QMainWindow>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include "browser-panel.hpp"
#include "poc_audio_source.h"
#include "round6.h"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <vector>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

/* Absolute path to a local music file, for the two bus experiments below: a
   long constant layer is unmistakable next to the pulsed tone. Not in the
   repo -- point it at any file before running those rounds. */
static const char *kBusMusicFile = "C:\\path\\to\\music.mp3";

/* PoC validation targets:
   1. toolchain builds and plugin loads in OBS 32.x
   2. browser panel (QCefWidget) inside a dock from a third-party plugin
   3. audio playback without any scene via output channel
   4. JS -> C++ channel (local HTTP server, page uses fetch()) */

#define POC_AUDIO_CHANNEL 62
#define POC_IMAGE_CHANNEL 61
#define POC_VOICE_CHANNEL_BASE 58 /* 58,59,60 for the chord */
#define POC_FADE_CHANNEL 57
#define POC_VIDEO_CHANNEL 56
#define POC_GEOM_CHANNEL 55
#define POC_MIX_CHANNEL 54
#define POC_BUS_CHANNEL 53
#define POC_BUSX_CHANNEL 52
#define POC_HTTP_PORT 42839

static QCef *cef = nullptr;
static obs_source_t *audio_source = nullptr;
static obs_source_t *image_source = nullptr;
static obs_source_t *voice_sources[3] = {nullptr, nullptr, nullptr};
static obs_source_t *fade_source = nullptr;
static obs_source_t *video_source = nullptr;
static obs_scene_t *geom_scene = nullptr;
static obs_source_t *geom_video = nullptr;
static obs_source_t *mix_source = nullptr;
static obs_scene_t *bus_scene = nullptr;
static obs_source_t *bus_src_a = nullptr;
static obs_source_t *bus_src_b = nullptr;
static obs_sceneitem_t *bus_item_b = nullptr;
static int bus_state = -1;
static QTimer *bus_pulse_timer = nullptr;
static QTimer *bus_scenevol_timer = nullptr;

/* --- Custom bus source (busx): a real public audio source in the mixer
   that internally mixes the audio of private member sources. Members are
   activated as active children of the bus, their direct output silenced
   (mixers 0, monitoring none); their audio reaches the bus via
   audio-capture callbacks and gets re-pushed with obs_source_output_audio.
   Member volume is applied manually in the mix (what spectra will do per
   cue); the bus fader/mute/tracks/monitoring are native OBS since the bus
   is an ordinary leaf audio source. */
static obs_source_t *busx_source = nullptr; /* the bus itself (public) */
static obs_source_t *busx_a = nullptr;      /* member: music (private) */
static obs_source_t *busx_b = nullptr;      /* member: tone (private) */
static int busx_state = -1;
static QTimer *busx_pulse_timer = nullptr;
static std::mutex busx_mx;
static std::deque<float> busx_b_buf[MAX_AUDIO_CHANNELS];
static size_t busx_channels = 2;
static uint32_t busx_rate = 48000;

static const char *busx_get_name(void *)
{
	return "Spectra PoC Bus";
}
static void *busx_create(obs_data_t *, obs_source_t *)
{
	return bzalloc(1);
}
static void busx_destroy(void *data)
{
	bfree(data);
}
static struct obs_source_info busx_info;

static void busx_register_source(void)
{
	busx_info.id = "spectra_poc_bus";
	busx_info.type = OBS_SOURCE_TYPE_INPUT;
	busx_info.output_flags = OBS_SOURCE_AUDIO;
	busx_info.get_name = busx_get_name;
	busx_info.create = busx_create;
	busx_info.destroy = busx_destroy;
	obs_register_source(&busx_info);
	obs_log(LOG_INFO, "PoC: custom bus source type registered");
}

/* member B (tone): buffer its samples, volume applied */
static void busx_capture_b(void *, obs_source_t *source, const struct audio_data *ad, bool muted)
{
	if (!ad->frames)
		return;
	float vol = muted ? 0.0f : obs_source_get_volume(source);
	std::lock_guard<std::mutex> lk(busx_mx);
	for (size_t ch = 0; ch < busx_channels; ch++) {
		const float *in = (const float *)ad->data[ch];
		if (!in)
			continue;
		for (uint32_t i = 0; i < ad->frames; i++)
			busx_b_buf[ch].push_back(in[i] * vol);
		/* cap at ~1s to bound memory if A stalls */
		while (busx_b_buf[ch].size() > busx_rate)
			busx_b_buf[ch].pop_front();
	}
}

/* member A (music) is the clock master: mix pending B samples into A's
   frames and push the result into the bus source */
static void busx_capture_a(void *, obs_source_t *source, const struct audio_data *ad, bool muted)
{
	if (!busx_source || !ad->frames)
		return;
	float vol = muted ? 0.0f : obs_source_get_volume(source);
	static std::vector<float> mix[MAX_AUDIO_CHANNELS];
	for (size_t ch = 0; ch < busx_channels; ch++) {
		mix[ch].resize(ad->frames);
		const float *in = (const float *)ad->data[ch];
		for (uint32_t i = 0; i < ad->frames; i++)
			mix[ch][i] = in ? in[i] * vol : 0.0f;
	}
	{
		std::lock_guard<std::mutex> lk(busx_mx);
		for (size_t ch = 0; ch < busx_channels; ch++) {
			size_t n = busx_b_buf[ch].size();
			if (n > ad->frames)
				n = ad->frames;
			for (size_t i = 0; i < n; i++) {
				mix[ch][i] += busx_b_buf[ch].front();
				busx_b_buf[ch].pop_front();
			}
		}
	}
	struct obs_source_audio out = {};
	for (size_t ch = 0; ch < busx_channels; ch++)
		out.data[ch] = (const uint8_t *)mix[ch].data();
	out.frames = ad->frames;
	out.format = AUDIO_FORMAT_FLOAT_PLANAR;
	out.samples_per_sec = busx_rate;
	out.speakers = (enum speaker_layout)busx_channels;
	out.timestamp = ad->timestamp;
	obs_source_output_audio(busx_source, &out);
}

static obs_source_t *busx_make_member(const char *label, const char *abs_or_data, bool absolute)
{
	obs_data_t *settings = obs_data_create();
	if (absolute) {
		obs_data_set_string(settings, "local_file", abs_or_data);
	} else {
		char *path = obs_module_file(abs_or_data);
		if (!path) {
			obs_data_release(settings);
			obs_log(LOG_ERROR, "PoC: %s not found in module data", abs_or_data);
			return nullptr;
		}
		obs_data_set_string(settings, "local_file", path);
		bfree(path);
	}
	obs_data_set_bool(settings, "looping", true);
	obs_source_t *src = obs_source_create_private("ffmpeg_source", label, settings);
	obs_data_release(settings);
	/* silence the member's direct path: its audio only reaches OBS
	   through the bus mix */
	obs_source_set_audio_mixers(src, 0);
	obs_source_set_monitoring_type(src, OBS_MONITORING_TYPE_NONE);
	return src;
}

static QByteArray poc_busx(void)
{
	busx_state = (busx_state + 1) % 4;
	QByteArray desc;
	switch (busx_state) {
	case 0: {
		struct obs_audio_info oai;
		if (obs_get_audio_info(&oai)) {
			busx_rate = oai.samples_per_sec;
			busx_channels = get_audio_channels(oai.speakers);
		}
		busx_source = obs_source_create("spectra_poc_bus", "Spectra Bus: Musica", nullptr, nullptr);
		obs_source_set_monitoring_type(busx_source, OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT);
		obs_set_output_source(POC_BUSX_CHANNEL, busx_source);

		busx_a = busx_make_member(
			"Spectra PoC BusX A",
			kBusMusicFile,
			true);
		obs_source_add_audio_capture_callback(busx_a, busx_capture_a, nullptr);
		obs_source_add_active_child(busx_source, busx_a);
		obs_source_media_restart(busx_a);
		desc = "bus-source creada (canal 52) + musica dentro (check: entrada 'Spectra Bus: Musica' en el mixer, musica sonando)";
		break;
	}
	case 1:
		busx_b = busx_make_member("Spectra PoC BusX B", "tone_e.wav", false);
		obs_source_add_audio_capture_callback(busx_b, busx_capture_b, nullptr);
		obs_source_add_active_child(busx_source, busx_b);
		obs_source_media_restart(busx_b);
		desc = "tono anadido al bus en caliente (check: musica + tono, una sola entrada en el mixer)";
		break;
	case 2:
		obs_source_set_volume(busx_b, 0.15f);
		desc = "miembro B al 15% via mezcla interna (check: tono baja, musica intacta, fader del mixer no se ha movido)";
		break;
	case 3:
		if (busx_pulse_timer)
			busx_pulse_timer->stop();
		obs_set_output_source(POC_BUSX_CHANNEL, nullptr);
		if (busx_a) {
			obs_source_remove_audio_capture_callback(busx_a, busx_capture_a, nullptr);
			obs_source_remove_active_child(busx_source, busx_a);
			obs_source_release(busx_a);
			busx_a = nullptr;
		}
		if (busx_b) {
			obs_source_remove_audio_capture_callback(busx_b, busx_capture_b, nullptr);
			obs_source_remove_active_child(busx_source, busx_b);
			obs_source_release(busx_b);
			busx_b = nullptr;
		}
		obs_source_release(busx_source);
		busx_source = nullptr;
		{
			std::lock_guard<std::mutex> lk(busx_mx);
			for (size_t ch = 0; ch < MAX_AUDIO_CHANNELS; ch++)
				busx_b_buf[ch].clear();
		}
		desc = "bus-source desmontada (check: la entrada desaparece del mixer)";
		break;
	}
	obs_log(LOG_INFO, "PoC: busx state %d (%s)", busx_state, desc.constData());
	return "{\"ok\":true,\"busx\":\"" + desc + "\"}";
}

/* pulses member B volume (mixed internally) over the constant music */
static QByteArray poc_busx_pulse(void)
{
	if (!busx_source || !busx_b)
		return "{\"ok\":false,\"pulse\":\"monta el busx con musica+tono primero (/busx x2)\"}";
	if (!busx_pulse_timer) {
		busx_pulse_timer = new QTimer();
		busx_pulse_timer->setInterval(700);
		QObject::connect(busx_pulse_timer, &QTimer::timeout, []() {
			if (!busx_b)
				return;
			float v = obs_source_get_volume(busx_b);
			obs_source_set_volume(busx_b, v < 0.5f ? 1.0f : 0.0f);
		});
	}
	if (busx_pulse_timer->isActive()) {
		busx_pulse_timer->stop();
		obs_source_set_volume(busx_b, 1.0f);
		obs_log(LOG_INFO, "PoC: busx pulse stopped");
		return "{\"ok\":true,\"pulse\":\"parado, tono fijo al 100%\"}";
	}
	busx_pulse_timer->start();
	obs_log(LOG_INFO, "PoC: busx pulse started");
	return "{\"ok\":true,\"pulse\":\"tono alternando cada 700ms sobre la musica, misma entrada de mixer\"}";
}
static bool image_visible = false;
static bool fade_playing = false;
static bool video_visible = false;
static bool geom_visible = false;
static int mix_state = -1;
static QTimer *fade_timer = nullptr;
static QTcpServer *http_server = nullptr;

static obs_source_t *poc_create_media_source(const char *data_file, const char *name, bool looping)
{
	char *path = obs_module_file(data_file);
	if (!path) {
		obs_log(LOG_ERROR, "%s not found in module data", data_file);
		return nullptr;
	}
	obs_data_t *settings = obs_data_create();
	obs_data_set_string(settings, "local_file", path);
	obs_data_set_bool(settings, "looping", looping);
	obs_source_t *src = obs_source_create("ffmpeg_source", name, settings, nullptr);
	obs_data_release(settings);
	obs_source_set_hidden(src, true);
	bfree(path);
	return src;
}

static void poc_play_sound(void)
{
	char *path = obs_module_file("beep.wav");
	if (!path) {
		obs_log(LOG_ERROR, "beep.wav not found in module data");
		return;
	}

	if (!audio_source) {
		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "local_file", path);
		obs_data_set_bool(settings, "looping", false);
		audio_source = obs_source_create("ffmpeg_source", "Spectra PoC Audio", settings, nullptr);
		obs_data_release(settings);
		obs_source_set_hidden(audio_source, true);
		obs_set_output_source(POC_AUDIO_CHANNEL, audio_source);
		obs_log(LOG_INFO, "PoC: audio source created on channel %d", POC_AUDIO_CHANNEL);
	} else {
		obs_source_media_restart(audio_source);
	}

	bfree(path);
	obs_log(LOG_INFO, "PoC: sound triggered from browser panel");
}

static bool poc_toggle_image(void)
{
	if (!image_source) {
		char *path = obs_module_file("overlay.png");
		if (!path) {
			obs_log(LOG_ERROR, "overlay.png not found in module data");
			return false;
		}
		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "file", path);
		image_source = obs_source_create("image_source", "Spectra PoC Image", settings, nullptr);
		obs_data_release(settings);
		obs_source_set_hidden(image_source, true);
		bfree(path);
	}

	image_visible = !image_visible;
	obs_set_output_source(POC_IMAGE_CHANNEL, image_visible ? image_source : nullptr);
	obs_log(LOG_INFO, "PoC: image %s on channel %d", image_visible ? "shown" : "hidden", POC_IMAGE_CHANNEL);
	return image_visible;
}

static void poc_play_chord(void)
{
	static const char *files[3] = {"voice1.wav", "voice2.wav", "voice3.wav"};
	for (int i = 0; i < 3; i++) {
		if (!voice_sources[i]) {
			voice_sources[i] = poc_create_media_source(files[i], files[i], false);
			obs_set_output_source(POC_VOICE_CHANNEL_BASE + i, voice_sources[i]);
		} else {
			obs_source_media_restart(voice_sources[i]);
		}
	}
	obs_log(LOG_INFO, "PoC: 3 simultaneous voices on channels %d-%d", POC_VOICE_CHANNEL_BASE,
		POC_VOICE_CHANNEL_BASE + 2);
}

static QByteArray poc_toggle_fade(void)
{
	if (!fade_playing) {
		if (fade_timer && fade_timer->isActive())
			fade_timer->stop();
		if (!fade_source) {
			fade_source = poc_create_media_source("loop.wav", "Spectra PoC Fade Loop", true);
			obs_set_output_source(POC_FADE_CHANNEL, fade_source);
		} else {
			obs_set_output_source(POC_FADE_CHANNEL, fade_source);
			obs_source_media_restart(fade_source);
		}
		obs_source_set_volume(fade_source, 1.0f);
		fade_playing = true;
		obs_log(LOG_INFO, "PoC: fade loop started");
		return "{\"ok\":true,\"fade\":\"loop iniciado\"}";
	}

	if (!fade_timer) {
		fade_timer = new QTimer();
		fade_timer->setInterval(20);
		QObject::connect(fade_timer, &QTimer::timeout, []() {
			float vol = obs_source_get_volume(fade_source);
			vol -= 0.02f * 0.5f; /* 20ms step, full ramp in 2s */
			if (vol <= 0.0f) {
				fade_timer->stop();
				obs_set_output_source(POC_FADE_CHANNEL, nullptr);
				obs_source_set_volume(fade_source, 1.0f);
				fade_playing = false;
				obs_log(LOG_INFO, "PoC: fade-out complete, source stopped");
			} else {
				obs_source_set_volume(fade_source, vol);
			}
		});
	}
	fade_timer->start();
	obs_log(LOG_INFO, "PoC: fade-out started (2s ramp)");
	return "{\"ok\":true,\"fade\":\"fade-out 2s\"}";
}

static QByteArray poc_video(void)
{
	if (video_visible) {
		obs_set_output_source(POC_VIDEO_CHANNEL, nullptr);
		video_visible = false;
		obs_log(LOG_INFO, "PoC: video hidden");
		return "{\"ok\":true,\"video\":\"oculto\"}";
	}

	if (!video_source) {
		QWidget *main_window = (QWidget *)obs_frontend_get_main_window();
		QString file = QFileDialog::getOpenFileName(main_window, "Spectra PoC - elegir video", QString(),
							    "Video (*.mp4 *.mkv *.mov *.webm);;Todos (*.*)");
		if (file.isEmpty())
			return "{\"ok\":true,\"video\":\"cancelado\"}";

		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "local_file", file.toUtf8().constData());
		obs_data_set_bool(settings, "looping", true);
		video_source = obs_source_create("ffmpeg_source", "Spectra PoC Video", settings, nullptr);
		obs_data_release(settings);
		obs_source_set_hidden(video_source, true);
		obs_log(LOG_INFO, "PoC: video source created from native file dialog: %s",
			file.toUtf8().constData());
	}

	obs_set_output_source(POC_VIDEO_CHANNEL, video_source);
	obs_source_media_restart(video_source);
	video_visible = true;
	obs_log(LOG_INFO, "PoC: video shown on channel %d", POC_VIDEO_CHANNEL);
	return "{\"ok\":true,\"video\":\"reproduciendo\"}";
}

/* Round 3: geometry via private scene wrapping a media source on an output
   channel. Validates: position, scale, rotation (scene item transform) and
   opacity (color filter), i.e. cue-style video geometry over the program. */
static QByteArray poc_geom(void)
{
	if (geom_visible) {
		obs_set_output_source(POC_GEOM_CHANNEL, nullptr);
		geom_visible = false;
		obs_log(LOG_INFO, "PoC: geom scene hidden");
		return "{\"ok\":true,\"geom\":\"oculto\"}";
	}

	if (!geom_scene) {
		QWidget *main_window = (QWidget *)obs_frontend_get_main_window();
		QString file = QFileDialog::getOpenFileName(main_window, "Spectra PoC - video para geometria",
							    QString(),
							    "Video (*.mp4 *.mkv *.mov *.webm);;Todos (*.*)");
		if (file.isEmpty())
			return "{\"ok\":true,\"geom\":\"cancelado\"}";

		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "local_file", file.toUtf8().constData());
		obs_data_set_bool(settings, "looping", true);
		geom_video = obs_source_create("ffmpeg_source", "Spectra PoC Geom Video", settings, nullptr);
		obs_data_release(settings);
		obs_source_set_hidden(geom_video, true);

		obs_data_t *fsettings = obs_data_create();
		obs_data_set_double(fsettings, "opacity", 0.6);
		/* color_filter (v1) reads opacity as int 0-100; v2 as float 0-1 */
		obs_source_t *opacity_filter =
			obs_source_create("color_filter_v2", "Spectra PoC Opacity", fsettings, nullptr);
		obs_data_release(fsettings);
		obs_source_filter_add(geom_video, opacity_filter);
		obs_source_release(opacity_filter);

		geom_scene = obs_scene_create_private("Spectra PoC Geom Scene");
		obs_sceneitem_t *item = obs_scene_add(geom_scene, geom_video);

		struct obs_video_info ovi;
		obs_get_video_info(&ovi);
		struct vec2 pos = {(float)ovi.base_width * 0.45f, (float)ovi.base_height * 0.05f};
		struct vec2 scale = {0.5f, 0.5f};
		obs_sceneitem_set_pos(item, &pos);
		obs_sceneitem_set_scale(item, &scale);
		obs_sceneitem_set_rot(item, 15.0f);

		obs_log(LOG_INFO, "PoC: geom scene created (pos %.0f,%.0f scale 0.5 rot 15 opacity 0.6)",
			pos.x, pos.y);
	}

	obs_set_output_source(POC_GEOM_CHANNEL, obs_scene_get_source(geom_scene));
	obs_source_media_restart(geom_video);
	geom_visible = true;
	obs_log(LOG_INFO, "PoC: geom scene shown on channel %d", POC_GEOM_CHANNEL);
	return "{\"ok\":true,\"geom\":\"escala 50%, rot 15, opacidad 60%\"}";
}

/* Round 3: audio routing semantics. Cycles through mixer track masks and
   monitoring types on a looping source. Observable in the OBS mixer and
   Advanced Audio Properties. */
static QByteArray poc_audiomix(void)
{
	if (!mix_source) {
		mix_source = poc_create_media_source("loop.wav", "Spectra PoC Mix Loop", true);
		if (!mix_source)
			return "{\"ok\":false}";
	}

	mix_state = (mix_state + 1) % 4;
	QByteArray desc;
	switch (mix_state) {
	case 0:
		obs_set_output_source(POC_MIX_CHANNEL, mix_source);
		obs_source_media_restart(mix_source);
		obs_source_set_audio_mixers(mix_source, 0x3); /* tracks 1+2 */
		obs_source_set_monitoring_type(mix_source, OBS_MONITORING_TYPE_NONE);
		desc = "tracks 1+2, sin monitor";
		break;
	case 1:
		obs_source_set_audio_mixers(mix_source, 0); /* no tracks */
		obs_source_set_monitoring_type(mix_source, OBS_MONITORING_TYPE_MONITOR_ONLY);
		desc = "solo monitor, sin tracks";
		break;
	case 2:
		obs_source_set_audio_mixers(mix_source, 0x3F); /* all 6 tracks */
		obs_source_set_monitoring_type(mix_source, OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT);
		desc = "todos los tracks + monitor";
		break;
	case 3:
		obs_set_output_source(POC_MIX_CHANNEL, nullptr);
		desc = "parado";
		break;
	}
	obs_log(LOG_INFO, "PoC: audiomix state %d (%s)", mix_state, desc.constData());
	return "{\"ok\":true,\"mix\":\"" + desc + "\"}";
}

/* Bus-scene verification (plan 3b gate): a persistent private scene on one
   output channel acting as an audio bus for several member media sources.
   Each call advances one state; the response says what to listen for.
   Checks: (1) mix of simultaneous sources, (2) scene volume scales the mix,
   (3) per-source volume still works, (4) tracks/monitoring set on the scene
   apply, (5) hot add/remove of items, (6) what the OBS mixer shows. */
static QByteArray poc_bus(void)
{
	bus_state = (bus_state + 1) % 8;
	QByteArray desc;
	switch (bus_state) {
	case 0: {
		if (!bus_src_a) {
			/* real music file (absolute path) so the constant layer is
			   unmistakable next to the pulsed tone */
			obs_data_t *asettings = obs_data_create();
			obs_data_set_string(
				asettings, "local_file",
				kBusMusicFile);
			obs_data_set_bool(asettings, "looping", true);
			bus_src_a = obs_source_create("ffmpeg_source", "Spectra PoC Bus A", asettings, nullptr);
			obs_data_release(asettings);
			obs_source_set_hidden(bus_src_a, true);
		}
		if (!bus_src_a) {
			bus_state = -1;
			return "{\"ok\":false}";
		}
		bus_scene = obs_scene_create_private("Spectra PoC Bus Scene");
		obs_scene_add(bus_scene, bus_src_a);
		obs_source_t *scene_src = obs_scene_get_source(bus_scene);
		obs_source_set_audio_mixers(scene_src, 0x3); /* tracks 1+2 */
		obs_source_set_monitoring_type(scene_src, OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT);
		obs_set_output_source(POC_BUS_CHANNEL, scene_src);
		obs_source_media_restart(bus_src_a);
		desc = "escena-bus creada, loop A sonando (check: se oye A; mixer: que aparece?)";
		break;
	}
	case 1:
		if (!bus_src_b)
			bus_src_b = poc_create_media_source("tone_e.wav", "Spectra PoC Bus B", true);
		bus_item_b = obs_scene_add(bus_scene, bus_src_b);
		obs_source_media_restart(bus_src_b);
		desc = "item B anadido en caliente (check 1+5: mezcla A+B, A no se corta)";
		break;
	case 2:
		obs_source_set_volume(obs_scene_get_source(bus_scene), 0.2f);
		desc = "volumen de escena 20% (check 2: la mezcla entera baja)";
		break;
	case 3:
		obs_source_set_volume(obs_scene_get_source(bus_scene), 1.0f);
		obs_source_set_volume(bus_src_a, 0.1f);
		desc = "escena 100%, source A al 10% (check 3: A baja, B intacta)";
		break;
	case 4:
		obs_source_set_volume(bus_src_a, 1.0f);
		obs_sceneitem_remove(bus_item_b);
		bus_item_b = nullptr;
		desc = "item B quitado en caliente (check 5: solo A, sin corte)";
		break;
	case 5:
		obs_source_set_monitoring_type(obs_scene_get_source(bus_scene), OBS_MONITORING_TYPE_NONE);
		desc = "monitoring de escena a none (check 4: silencio en monitor)";
		break;
	case 6:
		obs_source_set_monitoring_type(obs_scene_get_source(bus_scene),
					       OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT);
		desc = "monitoring de vuelta (check 4: A vuelve a oirse)";
		break;
	case 7:
		obs_set_output_source(POC_BUS_CHANNEL, nullptr);
		obs_scene_release(bus_scene);
		bus_scene = nullptr;
		obs_source_release(bus_src_a);
		bus_src_a = nullptr;
		if (bus_src_b) {
			obs_source_release(bus_src_b);
			bus_src_b = nullptr;
		}
		desc = "bus desmontado";
		break;
	}
	obs_log(LOG_INFO, "PoC: bus state %d (%s)", bus_state, desc.constData());
	return "{\"ok\":true,\"bus\":\"" + desc + "\"}";
}

/* Pulses member source B (volume 0 <-> 1 every 700 ms) so two sounds
   sharing one bus scene are unmistakable by ear. */
static QByteArray poc_bus_pulse(void)
{
	if (!bus_scene || !bus_src_b)
		return "{\"ok\":false,\"pulse\":\"monta el bus con A+B primero (/bus x2)\"}";
	if (!bus_pulse_timer) {
		bus_pulse_timer = new QTimer();
		bus_pulse_timer->setInterval(700);
		QObject::connect(bus_pulse_timer, &QTimer::timeout, []() {
			if (!bus_src_b)
				return;
			float v = obs_source_get_volume(bus_src_b);
			obs_source_set_volume(bus_src_b, v < 0.5f ? 1.0f : 0.0f);
		});
	}
	if (bus_pulse_timer->isActive()) {
		bus_pulse_timer->stop();
		obs_source_set_volume(bus_src_b, 1.0f);
		obs_log(LOG_INFO, "PoC: bus pulse stopped");
		return "{\"ok\":true,\"pulse\":\"parado, B fija al 100%\"}";
	}
	bus_pulse_timer->start();
	obs_log(LOG_INFO, "PoC: bus pulse started (B alterna 0/100%% cada 700ms)");
	return "{\"ok\":true,\"pulse\":\"B alternando cada 700ms sobre A continua\"}";
}

/* Pulses the SCENE volume (1.0 <-> 0.1 every second): if scene volume
   scales the composited mix, the whole chord pumps audibly. */
static QByteArray poc_bus_scenevol(void)
{
	if (!bus_scene)
		return "{\"ok\":false,\"scenevol\":\"monta el bus primero (/bus)\"}";
	if (!bus_scenevol_timer) {
		bus_scenevol_timer = new QTimer();
		bus_scenevol_timer->setInterval(1000);
		QObject::connect(bus_scenevol_timer, &QTimer::timeout, []() {
			if (!bus_scene)
				return;
			obs_source_t *s = obs_scene_get_source(bus_scene);
			float v = obs_source_get_volume(s);
			float next = v > 0.5f ? 0.1f : 1.0f;
			obs_source_set_volume(s, next);
			obs_log(LOG_INFO, "PoC: scene volume -> %.0f%%", next * 100.0f);
		});
	}
	if (bus_scenevol_timer->isActive()) {
		bus_scenevol_timer->stop();
		obs_source_set_volume(obs_scene_get_source(bus_scene), 1.0f);
		obs_log(LOG_INFO, "PoC: scene-volume pulse stopped");
		return "{\"ok\":true,\"scenevol\":\"parado, escena al 100%\"}";
	}
	bus_scenevol_timer->start();
	obs_log(LOG_INFO, "PoC: scene-volume pulse started (100%%/10%% cada 1s)");
	return "{\"ok\":true,\"scenevol\":\"volumen de escena alternando 100/10 cada 1s\"}";
}

/* Defined below, next to the round 4/5 sources they act on. Declared here
   because the HTTP server is written before them. */
static QByteArray poc_go(void);
static QByteArray poc_transport_simple(const char *what);
static QByteArray poc_seek(const QByteArray &req);

static void poc_start_http_server(void)
{
	http_server = new QTcpServer();

	QObject::connect(http_server, &QTcpServer::newConnection, []() {
		while (QTcpSocket *sock = http_server->nextPendingConnection()) {
			QObject::connect(sock, &QTcpSocket::readyRead, [sock]() {
				QByteArray req = sock->readAll();
				QByteArray body = "{\"ok\":false}";
				if (req.startsWith("GET /go")) {
					body = poc_go();
				} else if (req.startsWith("GET /pause")) {
					body = poc_transport_simple("pause");
				} else if (req.startsWith("GET /resume")) {
					body = poc_transport_simple("resume");
				} else if (req.startsWith("GET /stop")) {
					body = poc_transport_simple("stop");
				} else if (req.startsWith("GET /seek")) {
					body = poc_seek(req);
				} else if (req.startsWith("GET /play")) {
					poc_play_sound();
					body = "{\"ok\":true}";
				} else if (req.startsWith("GET /image")) {
					bool shown = poc_toggle_image();
					body = shown ? "{\"ok\":true,\"image\":\"shown\"}"
						     : "{\"ok\":true,\"image\":\"hidden\"}";
				} else if (req.startsWith("GET /multi")) {
					poc_play_chord();
					body = "{\"ok\":true,\"multi\":\"3 voces\"}";
				} else if (req.startsWith("GET /fade")) {
					body = poc_toggle_fade();
				} else if (req.startsWith("GET /video")) {
					body = poc_video();
				} else if (req.startsWith("GET /geom")) {
					body = poc_geom();
				} else if (req.startsWith("GET /audiomix")) {
					body = poc_audiomix();
				} else if (req.startsWith("GET /buspulse")) {
					body = poc_bus_pulse();
				} else if (req.startsWith("GET /busscenevol")) {
					body = poc_bus_scenevol();
				} else if (req.startsWith("GET /busxpulse")) {
					body = poc_busx_pulse();
				} else if (req.startsWith("GET /busx")) {
					body = poc_busx();
				} else if (req.startsWith("GET /bus")) {
					body = poc_bus();
				}
				QByteArray resp = "HTTP/1.1 200 OK\r\n"
						  "Content-Type: application/json\r\n"
						  "Access-Control-Allow-Origin: *\r\n"
						  "Connection: close\r\n"
						  "Content-Length: " +
						  QByteArray::number(body.size()) + "\r\n\r\n" + body;
				sock->write(resp);
				sock->disconnectFromHost();
			});
			QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
		}
	});

	if (http_server->listen(QHostAddress::LocalHost, POC_HTTP_PORT))
		obs_log(LOG_INFO, "PoC: HTTP server on 127.0.0.1:%d", POC_HTTP_PORT);
	else
		obs_log(LOG_ERROR, "PoC: HTTP server failed to listen on port %d", POC_HTTP_PORT);
}

static bool poc_create_dock(void)
{
	cef = obs_browser_init_panel();
	if (!cef) {
		obs_log(LOG_ERROR, "PoC: obs-browser panel API unavailable (QCef null)");
		return false;
	}
	obs_log(LOG_INFO, "PoC: QCef obtained, panel API version %d", obs_browser_qcef_version());

	cef->init_browser();
	cef->wait_for_browser_init();

	char *html_path = obs_module_file("panel.html");
	if (!html_path) {
		obs_log(LOG_ERROR, "panel.html not found in module data");
		return false;
	}
	std::string url = QUrl::fromLocalFile(QString::fromUtf8(html_path)).toString().toStdString();
	bfree(html_path);

	QWidget *container = new QWidget();
	QVBoxLayout *layout = new QVBoxLayout(container);
	layout->setContentsMargins(0, 0, 0, 0);
	QCefWidget *browser = cef->create_widget(container, url, nullptr);
	layout->addWidget(browser);

	obs_frontend_add_dock_by_id("spectra_poc_dock", "Spectra PoC", container);
	obs_log(LOG_INFO, "PoC: dock registered with URL %s", url.c_str());
	return true;
}

// ---- Round 4: own audio decoding ----
//
// S1 puts our source straight on an output channel. S2 makes it a bus member
// whose audio is captured and re-injected by a second source, which is what the
// product's bus does. S2 exists because S1 alone would validate a configuration
// the product will not use: the bus has no cadence of its own, it rides the
// clock member's capture callback -- and that callback still fires for a source
// we feed ourselves, so the cadence becomes ours. That is the thing to test.

#define POC_ROUND4_CHANNEL 51         // 52-62 are taken by the earlier rounds
#define POC_ROUND4_CONTROL_CHANNEL 50

// Round 5 question 1: one channel per instance, below everything round 4 uses.
#define POC_ROUND5_BASE 40
#define POC_ROUND5_MAX 8

static obs_source_t *round4_member = nullptr;
static obs_source_t *round4_bus = nullptr;
static obs_source_t *round4_control = nullptr;
static std::vector<obs_source_t *> round5_instances;

static void round4_member_audio(void *, obs_source_t *, const struct audio_data *audio,
				bool muted)
{
	if (!round4_bus || !audio->frames || muted)
		return;
	struct obs_source_audio out = {};
	out.data[0] = audio->data[0];
	out.frames = audio->frames;
	out.format = AUDIO_FORMAT_FLOAT_PLANAR;
	out.samples_per_sec = audio_output_get_sample_rate(obs_get_audio());
	out.speakers = SPEAKERS_MONO;
	out.timestamp = audio->timestamp;
	obs_source_output_audio(round4_bus, &out);
}

/* Round 5, question 1: N sources at once, each with its own clock thread, on a
   machine with 4 hardware threads. What is under test is whether the cadence
   survives N, and each instance's trace answers that on its own.

   Independent output channels rather than one bus, because the bus of round 4
   does not mix: round4_member_audio re-injects whatever member fires, so with N
   members the last one to arrive would win and the run would measure that
   instead. A real N-member mix of own-decoded sources is a separate question and
   has never been built here. */
static void poc_round5_multi(int n)
{
	if (n > POC_ROUND5_MAX)
		n = POC_ROUND5_MAX;
	for (int i = 0; i < n; i++) {
		obs_data_t *st = obs_data_create();
		obs_data_set_int(st, "index", i + 1);
		char name[64];
		std::snprintf(name, sizeof(name), "spectra-poc-audio-%d", i + 1);
		obs_source_t *src = obs_source_create_private("spectra_poc_audio", name, st);
		obs_data_release(st);
		if (!src) {
			obs_log(LOG_WARNING, "[poc] round 5 instance %d failed to create", i + 1);
			continue;
		}
		obs_source_set_hidden(src, true);
		obs_set_output_source(POC_ROUND5_BASE + i, src);
		round5_instances.push_back(src);
	}
	/* Started only after all of them exist, so the run is N threads competing
	   from the start rather than a staircase of them coming up one decode
	   apart. */
	for (obs_source_t *src : round5_instances)
		poc_audio_start(src);
	obs_log(LOG_INFO, "[poc] round 5: %d instances on channels %d-%d",
		(int)round5_instances.size(), POC_ROUND5_BASE,
		POC_ROUND5_BASE + (int)round5_instances.size() - 1);
}

static void poc_round4_start(void)
{
	/* Round 6 first, and it brings its own material: it takes one file per
	   member, so SPECTRA_POC_FILE says nothing about whether it was asked
	   for. Dispatching from here rather than from obs_module_post_load is
	   deliberate -- this function runs on FINISHED_LOADING, which is the s109
	   fix, and round 6 needs it for exactly the same reason. */
	if (getenv("SPECTRA_POC_ROUND6")) {
		round6_start();
		return;
	}

	if (!getenv("SPECTRA_POC_FILE"))
		return;   // round 4 not requested; leave the earlier rounds alone
	if (round4_member || !round5_instances.empty())
		return;   // the frontend event can fire more than once per run

	if (const char *n_env = getenv("SPECTRA_POC_INSTANCES")) {
		const int n = std::atoi(n_env);
		if (n > 0) {
			poc_round5_multi(n);
			return;
		}
	}

	/* Private, not public. A public source belongs to the scene-collection
	   lifecycle: when OBS clears scene data it requires every source to be
	   released, and a plugin holding a reference triggers "Not all sources
	   were cleared when clearing scene data", after which OBS shuts itself
	   down to avoid data corruption. Measured: it did exactly that, and the
	   log named spectra-poc-audio. The product's bus members are private for
	   the same reason. */
	round4_member = obs_source_create_private("spectra_poc_audio", "spectra-poc-audio",
						  nullptr);
	if (!round4_member) {
		obs_log(LOG_WARNING, "[poc] round 4 source failed to create");
		return;
	}
	obs_source_set_hidden(round4_member, true);

	if (getenv("SPECTRA_POC_BUS")) {
		obs_data_t *bus_settings = obs_data_create();
		obs_data_set_bool(bus_settings, "sink", true);
		round4_bus = obs_source_create_private("spectra_poc_audio", "spectra-poc-bus",
						       bus_settings);
		obs_data_release(bus_settings);
		obs_source_set_hidden(round4_bus, true);
		obs_set_output_source(POC_ROUND4_CHANNEL, round4_bus);
		obs_source_add_active_child(round4_bus, round4_member);
		obs_source_add_audio_capture_callback(round4_member, round4_member_audio,
						      nullptr);
		obs_source_set_audio_mixers(round4_member, 0);
		obs_source_set_monitoring_type(round4_member, OBS_MONITORING_TYPE_NONE);
		obs_log(LOG_INFO, "[poc] round 4 started in S2 (bus member)");
	} else {
		obs_set_output_source(POC_ROUND4_CHANNEL, round4_member);
		obs_log(LOG_INFO, "[poc] round 4 started in S1 (direct channel)");
	}

	/* A2 records what is audible through the loopback, so the source has to
	   reach the monitor. It cannot be set from obs-websocket: the source is
	   private and hidden, so GetInputList never sees it. MONITOR_ONLY keeps it
	   out of the mix, which leaves the loopback as the only thing feeding the
	   recording -- the rig s104 built. */
	if (getenv("SPECTRA_POC_MONITOR")) {
		obs_source_t *target = round4_bus ? round4_bus : round4_member;
		obs_source_set_monitoring_type(target, OBS_MONITORING_TYPE_MONITOR_ONLY);
		obs_log(LOG_INFO, "[poc] monitoring set to MONITOR_ONLY");
	}

	/* Control: a stock ffmpeg_source on the same file, same monitoring, same
	   run. Without it, "our source is silent" cannot be told apart from "OBS
	   is not making sound right now" -- and the second one costs a session to
	   discover the hard way. Same lesson as s107, where the comparison against
	   a stock source was what decided the case. */
	if (getenv("SPECTRA_POC_CONTROL")) {
		obs_data_t *cs = obs_data_create();
		obs_data_set_string(cs, "local_file", getenv("SPECTRA_POC_FILE"));
		obs_data_set_bool(cs, "is_local_file", true);
		obs_data_set_bool(cs, "looping", true);
		round4_control = obs_source_create_private("ffmpeg_source",
							   "spectra-poc-control", cs);
		obs_data_release(cs);
		obs_set_output_source(POC_ROUND4_CONTROL_CHANNEL, round4_control);
		if (getenv("SPECTRA_POC_MONITOR"))
			obs_source_set_monitoring_type(round4_control,
						       OBS_MONITORING_TYPE_MONITOR_ONLY);
		obs_log(LOG_INFO, "[poc] control ffmpeg_source on channel %d",
			POC_ROUND4_CONTROL_CHANNEL);
	}

	/* Only now: the source is fully constructed and wired. Starting the clock
	   inside create() meant pushing audio into a source libobs had not
	   finished building. */
	poc_audio_start(round4_member);
}

/* Round 5, question 2: the transport. The source under test is whichever one
   the run created -- the round 4 member, or the first round 5 instance -- so a
   GO means the same thing in either configuration. */
static obs_source_t *poc_transport_target(void)
{
	if (round4_member)
		return round4_member;
	if (!round5_instances.empty())
		return round5_instances.front();
	return nullptr;
}

static QByteArray poc_go(void)
{
	obs_source_t *target = poc_transport_target();
	if (!target)
		return "{\"ok\":false,\"go\":\"no hay fuente del PoC en esta corrida\"}";
	/* The stamp is taken inside poc_audio_go, before the reader is touched.
	   Reporting it is the whole point: the probe subtracts it from the QPC of
	   the first sample over the threshold, and both come from the same clock. */
	const unsigned long long go_ns = poc_audio_go(target);
	obs_log(LOG_INFO, "[poc] GO at %llu", go_ns);
	return "{\"ok\":true,\"go_ns\":" + QByteArray::number((qulonglong)go_ns) + "}";
}

static QByteArray poc_transport_simple(const char *what)
{
	obs_source_t *target = poc_transport_target();
	if (!target)
		return "{\"ok\":false}";
	if (!strcmp(what, "pause"))
		poc_audio_pause(target);
	else if (!strcmp(what, "resume"))
		poc_audio_resume(target);
	else
		poc_audio_stop(target);
	obs_log(LOG_INFO, "[poc] transport: %s", what);
	return QByteArray("{\"ok\":true,\"transport\":\"") + what + "\"}";
}

static QByteArray poc_seek(const QByteArray &req)
{
	obs_source_t *target = poc_transport_target();
	if (!target)
		return "{\"ok\":false}";
	const int q = req.indexOf("ms=");
	const int ms = q >= 0 ? req.mid(q + 3).split(' ')[0].split('&')[0].toInt() : 0;
	poc_audio_seek(target, ms);
	obs_log(LOG_INFO, "[poc] seek to %d ms", ms);
	return "{\"ok\":true,\"seek_ms\":" + QByteArray::number(ms) + "}";
}

static void poc_round4_stop(void)
{
	round6_stop();   // no-op unless round 6 was the one that started
	for (size_t i = 0; i < round5_instances.size(); i++) {
		obs_set_output_source(POC_ROUND5_BASE + (int)i, nullptr);
		obs_source_release(round5_instances[i]);
	}
	round5_instances.clear();
	if (round4_bus) {
		obs_source_remove_audio_capture_callback(round4_member, round4_member_audio,
							 nullptr);
		obs_set_output_source(POC_ROUND4_CHANNEL, nullptr);
		obs_source_release(round4_bus);
		round4_bus = nullptr;
	} else if (round4_member) {
		obs_set_output_source(POC_ROUND4_CHANNEL, nullptr);
	}
	if (round4_member) {
		obs_source_release(round4_member);
		round4_member = nullptr;
	}
	if (round4_control) {
		obs_set_output_source(POC_ROUND4_CONTROL_CHANNEL, nullptr);
		obs_source_release(round4_control);
		round4_control = nullptr;
	}
}

bool obs_module_load(void)
{
	obs_log(LOG_INFO, "plugin loaded successfully (version %s)", PLUGIN_VERSION);
	busx_register_source();
	poc_audio_register();
	return true;
}

/* Round 4 cannot arm its output channels from post_load: the frontend clears
   every channel when it loads the scene collection, which happens after all
   modules have loaded.

     ClearSceneData(): for (int i = 0; i < MAX_CHANNELS; i++)
                           obs_set_output_source(i, nullptr);

   The source survives -- the plugin holds its own reference and the clock
   thread keeps pushing samples -- but it is on no channel, and the mix only
   accumulates from channel sources. That is why every take before this was
   silent while the derivation kept growing: measured on 32.1.1 (three takes in
   s108) and again on 32.2.1. Arming on FINISHED_LOADING puts the channel back
   after the clear. */
static void poc_frontend_event(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
		poc_round4_start();
}

void obs_module_post_load(void)
{
	poc_create_dock();
	poc_start_http_server();
	obs_frontend_add_event_callback(poc_frontend_event, nullptr);
}

void obs_module_unload(void)
{
	if (audio_source) {
		obs_set_output_source(POC_AUDIO_CHANNEL, nullptr);
		obs_source_release(audio_source);
		audio_source = nullptr;
	}
	if (image_source) {
		obs_set_output_source(POC_IMAGE_CHANNEL, nullptr);
		obs_source_release(image_source);
		image_source = nullptr;
	}
	for (int i = 0; i < 3; i++) {
		if (voice_sources[i]) {
			obs_set_output_source(POC_VOICE_CHANNEL_BASE + i, nullptr);
			obs_source_release(voice_sources[i]);
			voice_sources[i] = nullptr;
		}
	}
	if (fade_timer) {
		fade_timer->stop();
		delete fade_timer;
		fade_timer = nullptr;
	}
	if (fade_source) {
		obs_set_output_source(POC_FADE_CHANNEL, nullptr);
		obs_source_release(fade_source);
		fade_source = nullptr;
	}
	if (video_source) {
		obs_set_output_source(POC_VIDEO_CHANNEL, nullptr);
		obs_source_release(video_source);
		video_source = nullptr;
	}
	if (geom_scene) {
		obs_set_output_source(POC_GEOM_CHANNEL, nullptr);
		obs_scene_release(geom_scene);
		geom_scene = nullptr;
	}
	if (geom_video) {
		obs_source_release(geom_video);
		geom_video = nullptr;
	}
	if (mix_source) {
		obs_set_output_source(POC_MIX_CHANNEL, nullptr);
		obs_source_release(mix_source);
		mix_source = nullptr;
	}
	if (bus_pulse_timer) {
		bus_pulse_timer->stop();
		delete bus_pulse_timer;
		bus_pulse_timer = nullptr;
	}
	if (bus_scenevol_timer) {
		bus_scenevol_timer->stop();
		delete bus_scenevol_timer;
		bus_scenevol_timer = nullptr;
	}
	if (busx_pulse_timer) {
		busx_pulse_timer->stop();
		delete busx_pulse_timer;
		busx_pulse_timer = nullptr;
	}
	if (busx_source) {
		obs_set_output_source(POC_BUSX_CHANNEL, nullptr);
		if (busx_a) {
			obs_source_remove_audio_capture_callback(busx_a, busx_capture_a, nullptr);
			obs_source_release(busx_a);
			busx_a = nullptr;
		}
		if (busx_b) {
			obs_source_remove_audio_capture_callback(busx_b, busx_capture_b, nullptr);
			obs_source_release(busx_b);
			busx_b = nullptr;
		}
		obs_source_release(busx_source);
		busx_source = nullptr;
	}
	if (bus_scene) {
		obs_set_output_source(POC_BUS_CHANNEL, nullptr);
		obs_scene_release(bus_scene);
		bus_scene = nullptr;
	}
	if (bus_src_a) {
		obs_source_release(bus_src_a);
		bus_src_a = nullptr;
	}
	if (bus_src_b) {
		obs_source_release(bus_src_b);
		bus_src_b = nullptr;
	}
	if (http_server) {
		http_server->close();
		delete http_server;
		http_server = nullptr;
	}
	obs_frontend_remove_event_callback(poc_frontend_event, nullptr);
	poc_round4_stop();
	obs_log(LOG_INFO, "plugin unloaded");
}

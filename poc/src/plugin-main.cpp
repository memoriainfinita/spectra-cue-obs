/*
Spectra PoC
Copyright (C) 2026 mykl <elmmott@gmail.com>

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

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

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
   opacity (color filter), i.e. QLab-style video geometry over the program. */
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

static void poc_start_http_server(void)
{
	http_server = new QTcpServer();

	QObject::connect(http_server, &QTcpServer::newConnection, []() {
		while (QTcpSocket *sock = http_server->nextPendingConnection()) {
			QObject::connect(sock, &QTcpSocket::readyRead, [sock]() {
				QByteArray req = sock->readAll();
				QByteArray body = "{\"ok\":false}";
				if (req.startsWith("GET /play")) {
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

bool obs_module_load(void)
{
	obs_log(LOG_INFO, "plugin loaded successfully (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_post_load(void)
{
	poc_create_dock();
	poc_start_http_server();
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
	if (http_server) {
		http_server->close();
		delete http_server;
		http_server = nullptr;
	}
	obs_log(LOG_INFO, "plugin unloaded");
}

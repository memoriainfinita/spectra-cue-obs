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

#include <QTcpServer>
#include <QTcpSocket>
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
#define POC_HTTP_PORT 42839

static QCef *cef = nullptr;
static obs_source_t *audio_source = nullptr;
static obs_source_t *image_source = nullptr;
static bool image_visible = false;
static QTcpServer *http_server = nullptr;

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
	if (http_server) {
		http_server->close();
		delete http_server;
		http_server = nullptr;
	}
	obs_log(LOG_INFO, "plugin unloaded");
}

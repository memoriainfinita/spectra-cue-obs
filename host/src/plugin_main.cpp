// SPDX-License-Identifier: GPL-3.0
// Core and host headers FIRST: the core has a private Engine::emit method, and
// Qt defines `emit` as a keyword macro. Parsing the core headers before any Qt
// header (include guards keep them parsed once) avoids that macro collision.
#include <memory>
#include <string>

#include <spectra/engine_thread.h>
#include <spectra/show_io.h>
#include <spectra_host/app_settings.h>
#include <spectra_host/audio_cue.h>
#include <spectra_host/channel_pool.h>
#include "real_obs_backend.h"

// OBS + Qt afterwards (Qt now activates its emit/signals keyword macros).
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QVBoxLayout>
#include <QWidget>
#include <QUrl>

#include "browser-panel.hpp"

using namespace spectra;
using namespace spectra::host;

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

namespace {
CueTypeRegistry g_registry;
EventBus g_bus;
RealObsBackend g_backend;
std::unique_ptr<ChannelPool> g_pool;
std::unique_ptr<EngineThread> g_engine;
QCef* g_cef = nullptr;
obs_hotkey_id g_go_hotkey = OBS_INVALID_HOTKEY_ID;
}  // namespace

// Smoke-test harness (removed when the bridge lands in plan 3): GO from a hotkey.
static void on_go_hotkey(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    if (pressed && g_engine) {
        obs_log(LOG_INFO, "spectra: GO hotkey pressed");
        g_engine->post([](Engine& e) {
            // GO advances the playhead; on a one-cue list it runs off the end
            // after the first fire. Wrap back to the top so repeated GO keeps
            // firing during the smoke test. The real UI owns the playhead (plan 3).
            if (auto* list = e.show().active_list()) {
                if (list->playhead_cue_id.empty() && !list->cues.empty())
                    e.select(list->cues.front().id);
            }
            e.go();
        });
    }
}

bool obs_module_load(void) {
    obs_log(LOG_INFO, "spectra host loaded (version %s)", PLUGIN_VERSION);
    return true;
}

void obs_module_post_load(void) {
    AppSettings settings;  // TODO(plan 3): load from OBS config dir
    g_pool = std::make_unique<ChannelPool>(settings.pool_lo, settings.pool_hi);
    g_registry.register_type(
        std::make_shared<AudioCueType>(g_backend, *g_pool, settings.default_monitoring));
    // EngineThread runs its own loop and ticks every ~5 ms; we only post().
    g_engine = std::make_unique<EngineThread>(g_registry, g_bus);

    // Smoke-test telemetry: log engine events (skip the per-tick progress spam)
    // so the audio pipeline can be verified from the OBS log.
    g_bus.subscribe([](const Event& e) {
        if (e.type == EventType::cue_progress) return;
        if (e.type == EventType::cue_error || e.type == EventType::cue_broken)
            obs_log(LOG_WARNING, "spectra: %s cue=%s %s", event_type_name(e.type),
                    e.cue_id.c_str(), e.message.c_str());
        else
            obs_log(LOG_INFO, "spectra: event %s cue=%s", event_type_name(e.type),
                    e.cue_id.c_str());
    });

    // Smoke harness: load a bundled show and expose GO via a frontend hotkey.
    if (char* show = obs_module_file("test-show.spectra")) {
        std::string path = show;
        bfree(show);
        g_engine->post([path](Engine& e) {
            auto res = spectra::load_show(path);
            if (!res.ok) {
                obs_log(LOG_ERROR, "spectra: show load failed: %s", res.error.c_str());
                return;
            }
            e.load_show(std::move(res.show));
            // The show file never stores the playhead (opens cold), so place it
            // on the first cue of the active list; otherwise GO no-ops on an
            // empty playhead. The real UI (plan 3) owns the playhead.
            if (auto* list = e.show().active_list()) {
                if (!list->cues.empty()) e.select(list->cues.front().id);
                obs_log(LOG_INFO, "spectra: show loaded, %zu cues, playhead standing by",
                        list->cues.size());
            } else {
                obs_log(LOG_WARNING, "spectra: show loaded but no active list");
            }
        });
    }
    g_go_hotkey = obs_hotkey_register_frontend("spectra_go", "Spectra: GO", on_go_hotkey, nullptr);

    // CEF dock, per PoC (docs/poc-resultados.md). Placeholder page until plan 3.
    g_cef = obs_browser_init_panel();
    if (g_cef) {
        g_cef->init_browser();
        g_cef->wait_for_browser_init();
        if (char* html = obs_module_file("panel.html")) {
            std::string url = QUrl::fromLocalFile(QString::fromUtf8(html)).toString().toStdString();
            bfree(html);
            QWidget* container = new QWidget();
            QVBoxLayout* layout = new QVBoxLayout(container);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->addWidget(g_cef->create_widget(container, url, nullptr));
            obs_frontend_add_dock_by_id("spectra_dock", "Spectra", container);
        }
    }
}

void obs_module_unload(void) {
    if (g_go_hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(g_go_hotkey);
    if (g_engine) { g_engine->post([](Engine& e) { e.panic(); }); g_engine.reset(); }
    g_pool.reset();
    obs_log(LOG_INFO, "spectra host unloaded");
}

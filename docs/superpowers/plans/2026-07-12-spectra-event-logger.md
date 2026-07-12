# Spectra Event Logger Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Añadir un `EventLogger` propio que escribe los eventos del engine a un archivo JSONL por sesión, enriquecidos con número y nombre de cue, sin bloquear el hilo del engine.

**Architecture:** Un componente host en C++ estándar (sin Qt) que se suscribe al `EventBus`. En el hilo del engine formatea cada evento (filtrando spam, resolviendo `cue_id` desde un índice cacheado) y encola la línea; un hilo escritor propio drena la cola y escribe con flush. La resolución de nombres usa un `Poster` que refresca el índice en el hilo del engine (patrón `BusManager`).

**Tech Stack:** C++17, nlohmann::json (ya en el árbol del core), Catch2 amalgamated, CMake.

## Global Constraints

- C++ estándar 17, sin Qt ni libobs en `event_logger.h/.cpp` (debe compilar en el target `spectra-host-tests`).
- Sin cambios en el core (`core/`).
- El hilo del engine (`EventBus` listeners) nunca bloquea ni hace I/O (`engine_thread.h:15-16`).
- El log nunca puede tumbar el show: todo fallo degrada a no-op o se traga (`diseno.md` §5).
- Namespace host: `spectra::host`. Tipos del core: `spectra::` (`EventBus`, `Event`, `EventType`, `Show`, `Cue`, `Engine`).
- Build (CMake no está en PATH): anteponer `C:\Program Files\CMake\bin`. Configurar `cmake -S host -B host/build`; compilar `cmake --build host/build --config Debug`; ejecutar `host\build\Debug\spectra-host-tests.exe`.

---

### Task 1: `EventLogger` esqueleto, apertura de archivo y degradado a no-op

**Files:**
- Create: `host/include/spectra_host/event_logger.h`
- Create: `host/src/event_logger.cpp`
- Create: `host/tests/test_event_logger.cpp`
- Modify: `host/CMakeLists.txt` (añadir source al test target y al plugin target; añadir el test al test target)

**Interfaces:**
- Produces:
  - `struct spectra::host::CueRef { bool found=false; std::string number; std::string name; };`
  - `class spectra::host::EventLogger` con:
    - `using Poster = std::function<void(std::function<void(const spectra::Show&)>)>;`
    - `EventLogger(spectra::EventBus& bus, std::filesystem::path path, Poster poster = {});`
    - `~EventLogger();`
    - `bool active() const;` — `false` si el archivo no abrió (no-op).

- [ ] **Step 1: Write the failing test**

En `host/tests/test_event_logger.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch_amalgamated.hpp>
#include <spectra/events.h>
#include <spectra_host/event_logger.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace spectra;
using namespace spectra::host;

namespace {
std::filesystem::path temp_log_path(const std::string& stem) {
    auto p = std::filesystem::temp_directory_path() /
             ("spectra-test-" + stem + ".log");
    std::error_code ec;
    std::filesystem::remove(p, ec);
    return p;
}
std::vector<std::string> read_lines(const std::filesystem::path& p) {
    std::vector<std::string> out;
    std::ifstream in(p);
    for (std::string line; std::getline(in, line);)
        if (!line.empty()) out.push_back(line);
    return out;
}
}  // namespace

TEST_CASE("EventLogger degrades to no-op on unopenable path") {
    EventBus bus;
    // A path whose parent directory does not exist and is not created.
    std::filesystem::path bad = std::filesystem::temp_directory_path() /
        "spectra-no-such-dir-xyz" / "nope" / "x.log";
    std::error_code ec;
    std::filesystem::remove_all(bad.parent_path().parent_path(), ec);
    EventLogger logger(bus, bad, {});
    REQUIRE_FALSE(logger.active());
    // Emitting must not crash.
    Event e; e.type = EventType::cue_started; e.cue_id = "c1";
    bus.emit(e);
}

TEST_CASE("EventLogger opens the file and is active") {
    EventBus bus;
    auto path = temp_log_path("active");
    {
        EventLogger logger(bus, path, {});
        REQUIRE(logger.active());
    }
    REQUIRE(std::filesystem::exists(path));
}
```

- [ ] **Step 2: Create the header**

En `host/include/spectra_host/event_logger.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

#include <spectra/events.h>

namespace spectra { struct Show; }

namespace spectra::host {

struct CueRef {
    bool found = false;
    std::string number;
    std::string name;
};

// Subscribes to the EventBus and writes events as JSONL to `path`, one file
// per plugin session. Enrichment (cue number/name) uses a cached index
// refreshed on the engine thread via `poster`. All disk I/O happens on an
// owned writer thread; the engine thread never blocks (engine_thread.h:15-16).
class EventLogger {
public:
    using Poster = std::function<void(std::function<void(const spectra::Show&)>)>;

    EventLogger(spectra::EventBus& bus, std::filesystem::path path,
                Poster poster = {});
    ~EventLogger();

    EventLogger(const EventLogger&) = delete;
    EventLogger& operator=(const EventLogger&) = delete;

    // Unsubscribe from the bus. Idempotent. Must be called BEFORE the engine
    // thread joins (like BridgeServer::shutdown), so no in-flight event reaches
    // a half-destroyed logger; the object itself (queue, file, writer) stays
    // alive until the destructor, which runs AFTER the engine join.
    void shutdown();

    bool active() const { return active_; }

    // Rebuilds the id -> CueRef index from `show`. Called on the engine thread
    // (via the poster) in production; called directly in tests.
    void refresh_index(const spectra::Show& show);

private:
    void on_event(const spectra::Event& e);   // engine thread
    void writer_loop();                        // writer thread
    void enqueue(std::string line);            // engine thread -> queue

    spectra::EventBus& bus_;
    std::uint64_t subscription_ = 0;
    Poster poster_;

    std::ofstream file_;
    bool active_ = false;

    // Engine-thread-only state (no mutex).
    std::unordered_map<std::string, CueRef> index_;
    std::int64_t t0_ms_ = 0;

    // Shared queue (engine thread -> writer thread).
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<std::string> queue_;
    bool stopping_ = false;
    std::thread writer_;
};

}  // namespace spectra::host
```

- [ ] **Step 3: Create the implementation (skeleton for this task)**

En `host/src/event_logger.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/event_logger.h>

#include <chrono>

namespace spectra::host {

namespace {
std::int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(
               system_clock::now().time_since_epoch()).count();
}
}  // namespace

EventLogger::EventLogger(spectra::EventBus& bus, std::filesystem::path path,
                         Poster poster)
    : bus_(bus), poster_(std::move(poster)) {
    file_.open(path, std::ios::out | std::ios::app);
    if (!file_.is_open()) {
        active_ = false;
        return;  // no-op: do not subscribe, do not start the writer.
    }
    active_ = true;
    t0_ms_ = now_ms();
    writer_ = std::thread([this] { writer_loop(); });
    subscription_ = bus_.subscribe([this](const spectra::Event& e) { on_event(e); });
}

void EventLogger::shutdown() {
    if (subscription_) { bus_.unsubscribe(subscription_); subscription_ = 0; }
}

EventLogger::~EventLogger() {
    shutdown();  // idempotent: safe whether or not shutdown() was already called
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        stopping_ = true;
    }
    queue_cv_.notify_all();
    if (writer_.joinable()) writer_.join();
    if (file_.is_open()) file_.close();
}

void EventLogger::enqueue(std::string line) {
    {
        std::lock_guard<std::mutex> lk(queue_mutex_);
        queue_.push_back(std::move(line));
    }
    queue_cv_.notify_one();
}

void EventLogger::writer_loop() {
    for (;;) {
        std::deque<std::string> batch;
        {
            std::unique_lock<std::mutex> lk(queue_mutex_);
            queue_cv_.wait(lk, [this] { return stopping_ || !queue_.empty(); });
            batch.swap(queue_);
            if (batch.empty() && stopping_) return;
        }
        for (auto& line : batch) file_ << line << '\n';
        file_.flush();
    }
}

void EventLogger::refresh_index(const spectra::Show& /*show*/) {
    // Filled in Task 3.
}

void EventLogger::on_event(const spectra::Event& /*e*/) {
    // Filled in Task 2.
}

}  // namespace spectra::host
```

- [ ] **Step 4: Wire the build**

En `host/CMakeLists.txt`, añadir `src/event_logger.cpp` a la lista de sources del target `spectra-host-tests` (tras `src/media_import.cpp`, línea 33) y a la del target `spectra-obs` (tras `src/media_import.cpp`, línea 94). Añadir `tests/test_event_logger.cpp` al target de tests (tras `tests/test_media_import.cpp`, línea 52).

- [ ] **Step 5: Configure and build, verify the test fails first, then passes**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "[.]" "EventLogger*"
```
Expected: los dos casos de este task PASAN (no-op y active). Ejecutar la suite completa `host\build\Debug\spectra-host-tests.exe` y confirmar que sigue verde.

- [ ] **Step 6: Commit**

```
git add host/include/spectra_host/event_logger.h host/src/event_logger.cpp host/tests/test_event_logger.cpp host/CMakeLists.txt
git commit -m "feat(host): EventLogger skeleton with file open + no-op degrade"
```

---

### Task 2: Formateo JSONL, filtrado de spam y regla de `rel`

**Files:**
- Modify: `host/src/event_logger.cpp` (`on_event`)
- Modify: `host/tests/test_event_logger.cpp` (nuevos casos)

**Interfaces:**
- Consumes: `EventLogger` de Task 1, `spectra::Event` (`core/include/spectra/events.h`: `type`, `cue_id`, `message`), `spectra::event_type_name(EventType)`.
- Produces: cada evento no filtrado escribe una línea JSON con claves `t`, `rel`, `ev`, y `msg` cuando el evento trae `message`. (`cue`/`name` se añaden en Task 3.)

- [ ] **Step 1: Write the failing tests**

Añadir a `host/tests/test_event_logger.cpp`:

```cpp
#include <catch_amalgamated.hpp>   // already included above; harmless
#include <nlohmann/json.hpp>

TEST_CASE("EventLogger writes one JSONL line per non-spam event") {
    EventBus bus;
    auto path = temp_log_path("jsonl");
    {
        EventLogger logger(bus, path, {});
        Event started; started.type = EventType::cue_started; started.cue_id = "c1";
        bus.emit(started);
        Event progress; progress.type = EventType::cue_progress; progress.cue_id = "c1";
        bus.emit(progress);                 // filtered
        Event level; level.type = EventType::bus_level; level.bus_id = "main";
        bus.emit(level);                    // filtered
        Event broken; broken.type = EventType::cue_broken; broken.cue_id = "c1";
        broken.message = "file missing";
        bus.emit(broken);
    }  // dtor flushes + joins the writer
    auto lines = read_lines(path);
    REQUIRE(lines.size() == 2);
    auto j0 = nlohmann::json::parse(lines[0]);
    REQUIRE(j0["ev"] == "cue_started");
    REQUIRE(j0.contains("t"));
    REQUIRE(j0.contains("rel"));
    auto j1 = nlohmann::json::parse(lines[1]);
    REQUIRE(j1["ev"] == "cue_broken");
    REQUIRE(j1["msg"] == "file missing");
}

TEST_CASE("EventLogger rel resets on show_loaded") {
    EventBus bus;
    auto path = temp_log_path("rel");
    {
        EventLogger logger(bus, path, {});
        Event loaded; loaded.type = EventType::show_loaded;
        bus.emit(loaded);
        Event started; started.type = EventType::cue_started; started.cue_id = "c1";
        bus.emit(started);
    }
    auto lines = read_lines(path);
    REQUIRE(lines.size() == 2);
    auto loaded = nlohmann::json::parse(lines[0]);
    auto started = nlohmann::json::parse(lines[1]);
    REQUIRE(loaded["rel"].get<long long>() >= 0);
    REQUIRE(started["rel"].get<long long>() >= loaded["rel"].get<long long>());
    // show_loaded resets t0, so its own rel is ~0.
    REQUIRE(loaded["rel"].get<long long>() <= 50);
}
```

- [ ] **Step 2: Run to verify failure**

Run: `host\build\Debug\spectra-host-tests.exe "EventLogger writes one JSONL*"`
Expected: FAIL (hoy `on_event` no escribe nada; 0 líneas).

- [ ] **Step 3: Implement `on_event`**

Reemplazar el cuerpo de `on_event` en `host/src/event_logger.cpp` y añadir `#include <nlohmann/json.hpp>` arriba:

```cpp
void EventLogger::on_event(const spectra::Event& e) {
    using spectra::EventType;
    if (e.type == EventType::cue_progress || e.type == EventType::bus_level)
        return;  // per-tick spam

    // Runs on the engine thread inside emit(): must never throw (diseno.md §5).
    try {
        const std::int64_t t = now_ms();
        if (e.type == EventType::show_loaded) {
            t0_ms_ = t;
            if (poster_) poster_([this](const spectra::Show& s) { refresh_index(s); });
        } else if (e.type == EventType::show_edited) {
            if (poster_) poster_([this](const spectra::Show& s) { refresh_index(s); });
        }

        nlohmann::json j;
        j["t"] = t;
        j["rel"] = t - t0_ms_;
        j["ev"] = spectra::event_type_name(e.type);
        if (!e.message.empty()) j["msg"] = e.message;
        // cue / name added in Task 3.

        // error_handler_t::replace: invalid UTF-8 in a cue name / error message
        // is substituted, not thrown (dump() would otherwise throw type_error).
        enqueue(j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    } catch (...) {
        // Never let the logger take down the engine thread.
    }
}
```

- [ ] **Step 4: Run to verify pass**

Run: `host\build\Debug\spectra-host-tests.exe "EventLogger*"`
Expected: PASS en todos los casos EventLogger. Suite completa verde.

- [ ] **Step 5: Commit**

```
git add host/src/event_logger.cpp host/tests/test_event_logger.cpp
git commit -m "feat(host): EventLogger JSONL formatting, spam filter, rel rule"
```

---

### Task 3: Enriquecimiento con número/nombre desde el índice

**Files:**
- Modify: `host/src/event_logger.cpp` (`refresh_index`, `on_event`)
- Modify: `host/tests/test_event_logger.cpp` (nuevo caso)

**Interfaces:**
- Consumes: `spectra::Show::for_each_cue(const std::function<void(const Cue&)>&) const` (`show.h:88`), que "visits every list cue (recursive) then every owned button cue" — recorre todas las listas y las button cues embebidas, sin recursión manual; `spectra::Cue` (`cue.h`: `id`, `number`, `name`); `CueNumber::str()` (`cue_number.h:17`).
- Produces: cada evento con `cue_id` presente en el índice escribe además `cue` (número) y `name`.

Nota de modelo (confirmado en `show.h`): `Show` NO tiene un `cues` plano. Tiene `std::vector<CueList> lists` (`show.h:65`) y cada `CueList` tiene `std::vector<Cue> cues` (`show.h:56`). Por eso el índice se construye con `for_each_cue`, no recorriendo `show.cues`.

- [ ] **Step 1: Confirm for_each_cue**

`Show::for_each_cue` (`show.h:87-88`), `Cue::{id,number,name}` (`cue.h:62-64`) y `CueNumber::str()` (`cue_number.h:17`) ya están confirmados contra el código. No hay suposiciones pendientes en este task.

- [ ] **Step 2: Write the failing test**

Añadir a `host/tests/test_event_logger.cpp`:

```cpp
#include <spectra/show.h>
#include <spectra/cue.h>

TEST_CASE("EventLogger enriches events with cue number and name") {
    EventBus bus;
    auto path = temp_log_path("enrich");
    {
        EventLogger logger(bus, path, {});
        Cue c = Cue::make("3", "audio");
        c.name = "Intro music";
        const std::string id = c.id;
        Show show;
        CueList list;                       // Show holds lists, not a flat cues vector
        list.cues.push_back(c);
        show.lists.push_back(list);
        logger.refresh_index(show);         // direct call, no engine

        Event started; started.type = EventType::cue_started; started.cue_id = id;
        bus.emit(started);
    }
    auto lines = read_lines(path);
    REQUIRE(lines.size() == 1);
    auto j = nlohmann::json::parse(lines[0]);
    REQUIRE(j["cue"] == "3");
    REQUIRE(j["name"] == "Intro music");
}
```

- [ ] **Step 3: Implement `refresh_index` and extend `on_event`**

Reemplazar `refresh_index` en `host/src/event_logger.cpp` (añadir `#include <spectra/show.h>` y `#include <spectra/cue.h>`):

```cpp
void EventLogger::refresh_index(const spectra::Show& show) {
    index_.clear();
    show.for_each_cue([this](const spectra::Cue& c) {
        index_[c.id] = CueRef{true, c.number.str(), c.name};
    });
}
```

En `on_event`, tras construir `j["ev"]` y antes del `msg`, añadir la resolución:

```cpp
    if (!e.cue_id.empty()) {
        auto it = index_.find(e.cue_id);
        if (it != index_.end() && it->second.found) {
            j["cue"] = it->second.number;
            j["name"] = it->second.name;
        }
    }
```

`for_each_cue` (`show.h:88`) ya recorre todas las listas (recursivo por grupos) y las button cues embebidas; `CueNumber::str()` (`cue_number.h:17`) confirmado. Sin recursión manual.

- [ ] **Step 4: Run to verify pass**

Run: `host\build\Debug\spectra-host-tests.exe "EventLogger*"`
Expected: PASS. Suite completa verde.

- [ ] **Step 5: Commit**

```
git add host/src/event_logger.cpp host/tests/test_event_logger.cpp
git commit -m "feat(host): EventLogger cue number/name enrichment via cached index"
```

---

### Task 4: Integración en `plugin_main` (reemplaza la telemetría inline)

**Files:**
- Modify: `host/src/plugin_main.cpp` (bloque `g_bus.subscribe` de telemetría, líneas 139-148; instanciación tras el bridge; unload)

**Interfaces:**
- Consumes: `EventLogger` (Task 1-3), `obs_module_config_path` (OBS), `g_bus`, `g_engine`.
- Produces: instancia global `std::unique_ptr<spectra::host::EventLogger> g_logger;` viva durante la sesión del plugin.

- [ ] **Step 1: Add include and global**

En `host/src/plugin_main.cpp`, añadir `#include <spectra_host/event_logger.h>` junto a los otros includes de host, y declarar el global junto a los demás (`g_bridge`, etc.):

```cpp
static std::unique_ptr<spectra::host::EventLogger> g_logger;
```

- [ ] **Step 2: Build the log path and construct the logger**

Reemplazar el bloque de telemetría inline (`host/src/plugin_main.cpp:139-148`) por la construcción del logger + telemetría reducida a `obs_log`. Insertar tras crear `g_engine` y `set_poster` (el logger necesita `g_engine` para el poster):

```cpp
    // Own event log: one JSONL file per session under the config dir's logs/.
    {
        char* dir = obs_module_config_path("logs");
        std::filesystem::path logs_dir = dir ? dir : "";
        if (dir) bfree(dir);
        std::error_code ec;
        if (!logs_dir.empty()) std::filesystem::create_directories(logs_dir, ec);

        std::time_t now = std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm, &now);
        char stamp[32];
        std::strftime(stamp, sizeof(stamp), "spectra-%Y%m%d-%H%M%S.log", &tm);
        std::filesystem::path log_path = logs_dir.empty() ? "" : logs_dir / stamp;

        spectra::host::EventLogger::Poster poster =
            [](std::function<void(const spectra::Show&)> fn) {
                if (g_engine) g_engine->post([fn = std::move(fn)](spectra::Engine& e) {
                    fn(e.show());
                });
            };
        g_logger = std::make_unique<spectra::host::EventLogger>(g_bus, log_path, poster);
        if (g_logger->active())
            obs_log(LOG_INFO, "spectra: event log at %s", log_path.string().c_str());
        else
            obs_log(LOG_WARNING, "spectra: event log disabled (could not open file)");
    }

    // Reduced breadcrumb in the OBS log: only errors/broken.
    g_bus.subscribe([](const spectra::Event& e) {
        if (e.type == spectra::EventType::cue_error ||
            e.type == spectra::EventType::cue_broken)
            obs_log(LOG_WARNING, "spectra: %s cue=%s %s",
                    spectra::event_type_name(e.type), e.cue_id.c_str(),
                    e.message.c_str());
    });
```

Asegurar los includes `<ctime>` y `<filesystem>` (este último ya presente en el archivo).

- [ ] **Step 3: Hook into the unload order (mirror the BridgeServer contract)**

El contrato de orden actual (`plugin_main.cpp:199-207`): el bridge se DESUSCRIBE primero, pero se DESTRUYE después de `g_engine.reset()`, porque el engine sigue emitiendo hasta el join y un evento in-flight puede tocar un suscriptor (`events.h:71-72`: "an unsubscribed listener may still see one in-flight event"). El logger debe seguir el MISMO patrón: `shutdown()` (unsubscribe) antes del join; destrucción (join writer + close) después.

En `obs_module_unload`, modificar el bloque de teardown así:

```cpp
    if (g_bridge) g_bridge->shutdown();          // sockets + bus subscription down
    if (g_logger) g_logger->shutdown();          // logger bus subscription down too
    if (g_engine) g_engine.reset();              // join; in-flight posts see live bridge/buses/logger
    if (g_bridge) { delete g_bridge; g_bridge = nullptr; }
    g_logger.reset();                            // join writer + close file, AFTER the engine join
    g_buses.reset();
    g_pool.reset();
```

Razón: entre los `shutdown()` y el `g_engine.reset()`, el hilo del engine puede ejecutar un último `on_event` → `enqueue`; el logger sigue vivo (solo desuscrito), así que la cola y el archivo existen. Recién tras el join (no más eventos) se destruye el logger.

- [ ] **Step 4: Compile the plugin**

Configurar y compilar el target del plugin (state.md → "Plugin OBS"):

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: compila sin errores. (Si `host/build-plugin` no existe, configurarlo con el comando de `state.md` → Plugin OBS.)

- [ ] **Step 5: Commit**

```
git add host/src/plugin_main.cpp
git commit -m "feat(host): wire EventLogger into plugin_main, reduce obs_log to errors"
```

---

### Task 5: Despliegue y smoke en OBS real

**Files:** ninguno (verificación en runtime).

- [ ] **Step 1: Deploy the dll**

Cerrar OBS. Copiar `host/build-plugin/RelWithDebInfo/spectra-obs.dll` a `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (archivar el dll anterior con sufijo de fecha `.bak`, patrón de state.md). Relanzar OBS.

- [ ] **Step 2: Exercise the app and inspect the log**

Cargar el show, disparar unas cuantas cues (GO), provocar un broken (renombrar un archivo de media). Luego abrir el archivo más reciente en `%APPDATA%\obs-studio\plugins\spectra-obs\logs\` (o la ruta que reporte el `obs_log` "event log at ...").

Verificar (leyendo el archivo con Read/Grep):
- Una línea JSONL por evento, parseable.
- `cue_started` con `cue` y `name` correctos.
- `cue_broken` con `msg`.
- `rel` reinicia tras cargar el show.
- Sin líneas `cue_progress` ni `bus_level`.

- [ ] **Step 3: User smoke**

Handoff al usuario para el smoke manual: confirmar que el show corre sin jank (el hilo del engine no se bloquea) y que el log refleja lo ejecutado.

---

## Notas de cierre (no son tareas)

Tras el smoke OK: actualizar `state.md` (gap-check nº 5 resuelto, entrada en History) y considerar `acta add` no aplica aquí. El TODO de "varias cue lists" y "crosspoints" siguen abiertos.

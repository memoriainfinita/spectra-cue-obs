# PoC quinta ronda — salida propia y streaming — plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** medir si sacar el audio nosotros al dispositivo compra lo que creemos, cuánto tarda un GO
en sonar, y si el motor puede leer del disco en vez de tener el archivo entero en RAM.

**Architecture:** un solo dll con tres productores seleccionables por variable de entorno —el reloj
de la ronda 4, uno dirigido por el evento de WASAPI, y el lector de streaming—. El productor
dirigido por el dispositivo entrega **el mismo bloque** al dispositivo y a `obs_source_output_audio`,
lo que convierte la traza que ya existe en el medidor de deriva. La latencia se mide dentro del
proceso: un cliente de captura loopback sella la primera muestra sobre umbral con la marca QPC que
devuelve el propio motor de audio, y el GO se sella con `os_gettime_ns`, que sale del mismo QPC.

**Tech Stack:** C++17, WASAPI (`IAudioClient`, `IAudioRenderClient`, `IAudioCaptureClient`,
`IMMDeviceEnumerator`), libobs 32.2.1, FFmpeg de obs-deps 2026-07-15, Python 3 para las sondas,
CMake + VS 2022.

**Spec:** `docs/superpowers/specs/2026-08-16-poc-round5-own-output-and-streaming-design.md`

## Global Constraints

- **Cero archivos del producto tocados.** Todo vive en `poc/`. El producto está en `core/` y `host/`
- **Nada se sustituye**: el productor de la ronda 4 sigue siendo el camino por defecto, sin variable
  de entorno puesta. Las tomas de esta ronda se cruzan entre sí y una tiene que poder compararse con
  la ronda anterior sin recompilar
- **OBS relanzado limpio en cada toma**, con `poc/tools/run_take.ps1`. El búfer global de audio es
  monótono: una toma sobre una sesión que ya bufereó no puede hablar de búfer
- **Una sola cadena de salida activa por toma.** Con las dos abiertas la grabación es la suma
- **Una toma muda es un fallo, no un cero.** Toda toma se valida contra su propio suelo antes de
  contar nada
- **`CHECK` de `poc/tests/check.h`, nunca `assert`**: `RelWithDebInfo` define `NDEBUG` y compila
  `assert` fuera. Trece tests salieron "ok" sin comprobar nada por eso
- Endpoints de esta máquina, para las sondas:
  `synaptics = {0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}`,
  `philips = {0.0.0.00000000}.{f3366269-154a-46c1-a030-790fe22fe9c8}`
- Build: `cmake --build poc/build_x64 --config RelWithDebInfo`. Tests de C++ necesitan
  `poc/.deps/obs-deps-2026-07-15-x64/bin` en el PATH y `POC_MATERIAL_DIR` apuntando a `poc/tools`
- Despliegue: copiar `poc/build_x64/RelWithDebInfo/spectra-poc.dll` a
  `C:\ProgramData\obs-studio\plugins\spectra-poc\bin\64bit\`, con backup fechado al lado y sha256
  verificado. OBS tiene que estar cerrado: bloquea el dll

---

### Task 1: El material del banco vuelve a ser reproducible

`docs/poc-resultados.md` afirma que el material lo reproduce `make_material.py`, y **no es cierto
desde s109**: `material-48000-plain.wav` y su versión a -12 dBFS se generaron a mano y no están en el
guion. A2 se mide con ellos. Y B3 necesita un material nuevo que no existe.

**Files:**
- Modify: `poc/tools/make_material.py`
- Test: `poc/tools/test_make_material.py`

**Interfaces:**
- Produces: `make_plain(path, rate, amplitude)` y `make_burst(path, rate, silence_ms, tone_ms, amplitude)`

- [ ] **Step 1: Write the failing tests**

```python
def test_plain_material_is_one_constant_tone():
    # A2 counts transients with a second-difference detector. A frequency change
    # at the seam breaks it even when the splice is perfect: measured in s109,
    # 23 transients on marked material against 0 on plain, same mechanism.
    make_material.make_plain(p, 48000, 20000)
    a = read_samples(p)
    assert len(a) == 240000
    period = 48000 // 480
    for i in range(1000, 200000, 997):
        assert a[i] == a[i + period]        # exactly periodic, no marks

def test_burst_material_starts_in_true_silence():
    # B3 locates an attack. A continuous tone has none: the first sample over a
    # threshold depends on the threshold, not on the instant.
    make_material.make_burst(p, 48000, silence_ms=500, tone_ms=1500, amplitude=20000)
    a = read_samples(p)
    assert set(a[:48000 * 500 // 1000]) == {0}
    assert max(a[48000 * 500 // 1000:]) > 19000

def test_quiet_plain_is_twelve_db_down():
    make_material.make_plain(p, 48000, 5000)
    assert 4900 < max(read_samples(p)) <= 5000
```

- [ ] **Step 2: Run to verify they fail**

Run: `cd poc/tools && python test_make_material.py`
Expected: FAIL, `make_plain` no existe

- [ ] **Step 3: Implement**

```python
def make_plain(path, rate, amplitude):
    """Constant tone, no marks. The only material A2 and B2 can be counted on."""
    t = tone_set(rate)
    period = rate // t["body"]
    a = array.array("h")
    for i in range(rate * DURATION_MS // 1000):
        a.append(int(amplitude * math.sin(2 * math.pi * (i % period) / period)))
    _write_wav(path, a, rate)


def make_burst(path, rate, silence_ms, tone_ms, amplitude):
    """Silence, then full amplitude from a zero crossing. B3 needs an attack."""
    t = tone_set(rate)
    period = rate // t["body"]
    a = array.array("h", [0] * (rate * silence_ms // 1000))
    for i in range(rate * tone_ms // 1000):
        a.append(int(amplitude * math.sin(2 * math.pi * (i % period) / period)))
    _write_wav(path, a, rate)
```

Extraer `_write_wav(path, a, rate)` del cuerpo actual de `make_material` y usarlo en las tres.

- [ ] **Step 4: Run tests**

Expected: PASS. Después regenerar el material y comprobar contra los bytes ya existentes:
`python make_material.py` y `fc /b material-48000-plain.wav` contra el de s109 — tienen que ser
idénticos, o el guion no reproduce lo que se midió.

- [ ] **Step 5: Commit**

```bash
git add poc/tools/make_material.py poc/tools/test_make_material.py
git commit -m "fix(poc): make_material writes the plain and burst material too"
```

---

### Task 2: La pendiente, para que B1 pueda separar deriva de retraso

**Files:**
- Modify: `poc/tools/analyze_trace.py`
- Test: `poc/tools/test_analyze_trace.py`

**Interfaces:**
- Produces: `Report.slope_ms_per_min` (float), añadido al `Report` que ya existe

- [ ] **Step 1: Write the failing tests**

```python
def test_a_constant_offset_has_no_slope():
    # A clock that sits at a constant offset is not drifting. This is the case
    # A1 already passes and it must not start reporting drift.
    path = write_trace([(i, 500000) for i in range(3000)])   # 0.5 ms flat
    assert abs(analyze(path).slope_ms_per_min) < 0.01

def test_a_linear_drift_is_reported_in_ms_per_minute():
    # 1 ms per 2812 blocks is 1 ms per minute at 21.333 ms per block.
    blocks = 6000
    path = write_trace([(i, int(i * 1e6 / 2812)) for i in range(blocks)])
    assert 0.9 < analyze(path).slope_ms_per_min < 1.1

def test_one_spike_does_not_create_a_slope():
    # Lateness is spikes; drift is a line. Least squares over the whole run,
    # not a difference of two window medians, is what tells them apart.
    lags = [1000] * 3000
    lags[1500] = 150000000        # a 150 ms stall, the size measured with N=8
    path = write_trace(list(enumerate(lags)))
    assert abs(analyze(path).slope_ms_per_min) < 0.05
```

- [ ] **Step 2: Run to verify they fail**

Run: `cd poc/tools && python test_analyze_trace.py`
Expected: FAIL, `Report` no tiene `slope_ms_per_min`

- [ ] **Step 3: Implement**

```python
def _slope_ns_per_block(lags):
    """Least squares over the whole run. The median of the first window against
    the last cannot tell a line from a step, and the two failures look different:
    drift is the device crystal, a step is contention."""
    n = len(lags)
    if n < 2:
        return 0.0
    mean_x = (n - 1) / 2.0
    mean_y = sum(lags) / float(n)
    num = sum((i - mean_x) * (v - mean_y) for i, v in enumerate(lags))
    den = sum((i - mean_x) ** 2 for i in range(n))
    return num / den if den else 0.0
```

En `analyze`, con el bloque de 1024 muestras a 48 kHz (21,333 ms), o sea 2812,5 bloques por minuto:

```python
    slope = _slope_ns_per_block(lags) * (60.0 * 48000.0 / 1024.0) / 1000000.0
```

y añadir `slope_ms_per_min=slope` al `Report` y una línea al `__main__`.

- [ ] **Step 4: Run tests**

Expected: PASS. Y sobre una traza real de la pregunta 1, que no deriva:
`python analyze_trace.py %TEMP%\poc-r5-n8-trace.txt.1` tiene que dar pendiente cercana a cero.

- [ ] **Step 5: Commit**

```bash
git add poc/tools/analyze_trace.py poc/tools/test_analyze_trace.py
git commit -m "feat(poc): least-squares slope in the trace analyzer, for B1"
```

---

### Task 3: `WasapiOutput`, y qué formato acepta cada endpoint

El modo exclusivo **no negocia**: o el dispositivo acepta el formato, o falla. Esta tarea entrega
además el dato que hace falta antes de medir nada: qué acepta cada endpoint de esta máquina.

**Files:**
- Create: `poc/src/wasapi_output.h`, `poc/src/wasapi_output.cpp`
- Create: `poc/tests/wasapi_manual.cpp` (ejecutable de consola, fuera de OBS)
- Modify: `poc/CMakeLists.txt`

**Interfaces:**
- Produces:
  ```cpp
  struct WasapiFormat { int rate; int channels; int bits; bool is_float; };
  class WasapiOutput {
  public:
      bool open(const char* device_id, bool exclusive, int rate, int channels);
      WasapiFormat negotiated() const;   // lo que se abrió de verdad
      std::uint32_t buffer_frames() const;
      std::uint64_t stream_latency_ns() const;   // GetStreamLatency, para B4
      bool wait();                               // espera el evento del dispositivo
      std::uint32_t writable_frames();
      bool write(const float* mono, std::uint32_t frames);  // convierte al formato negociado
      void close();
  };
  ```

- [ ] **Step 1: Write the failing test**

La apertura del dispositivo no se puede probar sin dispositivo. Lo que sí se prueba offline es la
conversión al formato negociado, que es donde una cuantización escondida falsearía el recuento de
transitorios:

```cpp
// poc/tests/test_wasapi_format.cpp
static void float_to_int16_uses_the_same_divisor_as_the_decoder() {
    // 32768, matching the decoder. Scaling by 32767 moved 98% of samples by one
    // LSB in round 4 and made an exact loop look inexact.
    float in[3] = {0.0f, 1.0f, -1.0f};
    std::int16_t out[3];
    convert_to_int16(in, out, 3);
    CHECK(out[0] == 0);
    CHECK(out[1] == 32767);     // clamped, not wrapped
    CHECK(out[2] == -32768);
    printf("ok float_to_int16_uses_the_same_divisor_as_the_decoder\n");
}

static void float_passthrough_does_not_touch_the_samples() {
    float in[2] = {0.123456f, -0.7f}, out[2];
    convert_passthrough(in, out, 2);
    CHECK(out[0] == in[0]);
    CHECK(out[1] == in[1]);
    printf("ok float_passthrough_does_not_touch_the_samples\n");
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build poc/build_x64 --config RelWithDebInfo`
Expected: FAIL al compilar, `convert_to_int16` no existe

- [ ] **Step 3: Implement `WasapiOutput`**

Puntos que no se pueden improvisar, cada uno con su razón:

```cpp
// COM en el hilo que lo usa, no en el que lo crea.
CoInitializeEx(nullptr, COINIT_MULTITHREADED);

CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                 __uuidof(IMMDeviceEnumerator), (void**)&enumerator_);
enumerator_->GetDevice(wide_id, &device_);          // por id, nunca "default":
                                                    // el endpoint por defecto se movio
                                                    // solo dos veces en nueve horas (s109)
device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client_);

WAVEFORMATEXTENSIBLE want = {};                     // float32, rate, channels
WAVEFORMATEX* closest = nullptr;
HRESULT hr = client_->IsFormatSupported(share_mode, (WAVEFORMATEX*)&want, &closest);
// En exclusivo, closest sale nullptr y hr es S_FALSE o AUDCLNT_E_UNSUPPORTED_FORMAT:
// hay que probar candidatos (float32, int32, int24, int16) y quedarse con el primero
// que devuelva S_OK. Lo negociado se publica en negotiated() y se escribe en el
// resultado de la toma.

REFERENCE_TIME def_period = 0, min_period = 0;
client_->GetDevicePeriod(&def_period, &min_period);
hr = client_->Initialize(share_mode, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                         exclusive ? min_period : 0, exclusive ? min_period : 0,
                         format, nullptr);
if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
    // Contrato de WASAPI en exclusivo: recoger el tamaño alineado, SOLTAR el
    // cliente y volver a activarlo con la duracion que corresponde a ese tamaño.
    // Reinicializar el mismo cliente no esta permitido.
    UINT32 aligned = 0;
    client_->GetBufferSize(&aligned);
    ... reactivar y reinicializar con aligned ...
}
client_->SetEventHandle(event_);
client_->GetService(__uuidof(IAudioRenderClient), (void**)&render_);
client_->GetBufferSize(&buffer_frames_);
client_->Start();
```

`writable_frames()`: en compartido, `buffer_frames_ - GetCurrentPadding()`. En exclusivo dirigido por
evento, el búfer entero en cada evento.

- [ ] **Step 4: Run the format tests**

Run: `poc/build_x64/RelWithDebInfo/poc-tests.exe`
Expected: PASS

- [ ] **Step 5: El arnés de consola, y el dato que hace falta**

`wasapi_manual.cpp` abre el endpoint que se le pase, en compartido y en exclusivo, reproduce
`material-48000-plain.wav` 10 s e imprime lo negociado, el tamaño de búfer y `GetStreamLatency`.

Run:
```
wasapi_manual.exe "{0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}" shared
wasapi_manual.exe "{0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}" exclusive
```
Expected: suena en los dos, e imprime el formato negociado. **Anotar los dos formatos**: son un dato
del resultado, no un detalle de implementación.

- [ ] **Step 6: Commit**

```bash
git add poc/src/wasapi_output.h poc/src/wasapi_output.cpp poc/tests/wasapi_manual.cpp poc/tests/test_wasapi_format.cpp poc/CMakeLists.txt
git commit -m "feat(poc): WASAPI render client, shared and exclusive, with format negotiation"
```

---

### Task 4: Verificar el obstáculo antes de construir encima

El spec lo da por conocido y **no por verificado**: si la captura por loopback no oye un flujo
exclusivo, la sonda de B2 grabaría silencio y se leería como cero clicks. Un aprobado falso.

**Files:**
- Create: `poc/tools/verify_exclusive_deafness.md` (el resultado, con su método)

- [ ] **Step 1: Montar la toma**

Con OBS **cerrado** (esto no necesita OBS): `wasapi_manual.exe <synaptics> exclusive` reproduciendo,
y en paralelo una captura loopback del mismo endpoint. La captura puede ser el propio
`wasapi_manual.exe` en un segundo modo `loopback <id> <segundos> <salida.wav>`, para no depender de
OBS.

- [ ] **Step 2: El control, que es lo que hace válida la toma**

La misma pareja en **compartido**. Si el loopback tampoco oyera el compartido, la sonda está rota y
no se ha aprendido nada del exclusivo.

Expected: compartido con señal (pico claro sobre el suelo), exclusivo mudo.

- [ ] **Step 3: Escribir el resultado**

En `verify_exclusive_deafness.md`: los dos picos, el suelo de cada toma, y la conclusión. Si el
exclusivo **sí** se oyera, B4 deja de ser un modelo y pasa a medirse igual que B2: decirlo ahí y
corregir el spec.

- [ ] **Step 4: Commit**

```bash
git add poc/tools/verify_exclusive_deafness.md
git commit -m "docs(poc): verify whether loopback capture can hear an exclusive stream"
```

---

### Task 5: La sonda de latencia

**Files:**
- Create: `poc/src/loopback_probe.h`, `poc/src/loopback_probe.cpp`
- Create: `poc/tests/test_loopback_probe.cpp`

**Interfaces:**
- Produces:
  ```cpp
  // Devuelve el instante, en el dominio de os_gettime_ns, de la primera muestra
  // por encima del umbral. 0 si no hubo ninguna.
  class LoopbackProbe {
  public:
      bool start(const char* device_id, float threshold);
      std::uint64_t first_sound_ns() const;
      float floor_peak() const;    // pico observado antes del disparo: el suelo de esta toma
      void stop();
  };
  std::uint64_t qpc100_to_ns(std::uint64_t qpc100);
  ```

- [ ] **Step 1: Write the failing tests**

```cpp
static void the_threshold_is_crossed_at_the_first_sample_over_it() {
    float block[4] = {0.001f, 0.002f, 0.9f, 0.9f};
    // 48 kHz: sample 2 is 41666 ns after the block's own timestamp.
    CHECK(first_over(block, 4, 0.5f, 1000000000ULL, 48000) == 1000000000ULL + 41666ULL);
    printf("ok the_threshold_is_crossed_at_the_first_sample_over_it\n");
}

static void a_block_under_the_threshold_reports_nothing() {
    // A silent take must not produce a latency figure. Zero transients over
    // silence is a failed take, not a pass -- the same rule the recorder already
    // states, applied here.
    float block[3] = {0.01f, -0.02f, 0.0f};
    CHECK(first_over(block, 3, 0.5f, 0, 48000) == 0);
    printf("ok a_block_under_the_threshold_reports_nothing\n");
}

static void qpc_hundred_nanosecond_units_become_nanoseconds() {
    // IAudioCaptureClient hands back a QPC position in 100 ns units, and
    // os_gettime_ns is QueryPerformanceCounter converted to ns
    // (platform-windows.c). The two are the same clock, which is the whole
    // reason the GO stamp and the sound stamp can be subtracted.
    CHECK(qpc100_to_ns(12345) == 1234500);
    printf("ok qpc_hundred_nanosecond_units_become_nanoseconds\n");
}
```

- [ ] **Step 2: Run to verify they fail**

Run: `cmake --build poc/build_x64 --config RelWithDebInfo`
Expected: FAIL, `first_over` no existe

- [ ] **Step 3: Implement**

La captura se inicializa con `AUDCLNT_SHAREMODE_SHARED | AUDCLNT_STREAMFLAGS_LOOPBACK` y se **sondea
en bucle**, no por evento: el loopback no señala el evento de forma fiable. En cada `GetBuffer` llega
`pu64QPCPosition` en unidades de 100 ns, que es el instante del dispositivo y no el instante en que
nosotros leímos — usar el segundo metería el retraso de nuestro sondeo dentro de la latencia medida.

- [ ] **Step 4: Run tests**

Run: `poc/build_x64/RelWithDebInfo/poc-tests.exe`
Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add poc/src/loopback_probe.h poc/src/loopback_probe.cpp poc/tests/test_loopback_probe.cpp
git commit -m "feat(poc): in-process loopback probe timestamped from the device QPC"
```

---

### Task 6: El productor dirigido por el dispositivo

**Files:**
- Modify: `poc/src/poc_audio_source.cpp`
- Modify: `poc/src/plugin-main.cpp`

**Interfaces:**
- Consumes: `WasapiOutput` (Task 3)
- Produces: variable de entorno `SPECTRA_POC_DEVICE=<id>` y `SPECTRA_POC_EXCLUSIVE=1`

- [ ] **Step 1: El test que falla, y corre sin OBS**

El productor entero necesita dispositivo, pero la regla que decide sí se prueba offline: **un solo
bloque, dos consumidores**. Un doble del dispositivo y un doble del sumidero de OBS reciben el mismo
puntero y el mismo contenido:

```cpp
static void the_same_block_goes_to_the_device_and_to_obs() {
    FakeDevice dev; FakeSink obs;
    produce_one_block(&dev, &obs, reader, 1024);
    CHECK(dev.frames == 1024);
    CHECK(obs.frames == 1024);
    CHECK(memcmp(dev.data, obs.data, 1024 * sizeof(float)) == 0);
    printf("ok the_same_block_goes_to_the_device_and_to_obs\n");
}

static void the_timestamp_stays_on_the_nominal_rate() {
    // Anchor plus block number at 48000 exactly, even though the device asks at
    // its own crystal's pace. That divergence IS the measurement of B1: stamping
    // from the wall clock instead would hide the drift being measured.
    CHECK(stamp_for(1000, 0, 48000) == 1000);
    CHECK(stamp_for(1000, 1, 48000) == 1000 + 21333333);
    printf("ok the_timestamp_stays_on_the_nominal_rate\n");
}
```

- [ ] **Step 2: Run to verify they fail**

Expected: FAIL, `produce_one_block` no existe

- [ ] **Step 3: Implement**

Extraer de `clock_thread` la producción de un bloque (leer del `LoopReader`, grifo de derivación,
resamplear, entregar) a `produce_one_block`, y usarla desde los dos hilos: el de reloj de la ronda 4
y el nuevo, que en vez de `os_sleepto_ns` hace `out.wait()` y pregunta `writable_frames()`.

Con `SPECTRA_POC_DEVICE` sin poner, nada cambia: el hilo de la ronda 4 es el mismo de hoy.

- [ ] **Step 4: Run tests, build, deploy**

Expected: PASS. Después desplegar y una toma corta: OBS arranca, suena por el dispositivo, y la traza
crece.

- [ ] **Step 5: Commit**

```bash
git add poc/src/poc_audio_source.cpp poc/src/plugin-main.cpp poc/tests/
git commit -m "feat(poc): device-driven producer, one block to the device and to OBS"
```

---

### Task 7: El disparo, y lo que sella

**Files:**
- Modify: `poc/src/plugin-main.cpp` (servidor HTTP que ya existe en 127.0.0.1:42839)
- Modify: `poc/src/poc_audio_source.cpp`

**Interfaces:**
- Produces: `GET /go`, `GET /stop`, `GET /pause`, `GET /seek?ms=N`; la respuesta de `/go` lleva
  `{"ok":true,"go_ns":<uint64>}`

- [ ] **Step 1: Write the failing test**

```cpp
static void before_go_the_producer_delivers_silence_not_samples() {
    // The device client has to be streaming before GO or there is no latency to
    // measure: what is measured is GO to sound, with the queued silence in
    // front, and that queue is the buffer depth B3 publishes beside each figure.
    PocSource s; arm_without_go(&s);
    float block[1024];
    produce_one_block_into(&s, block, 1024);
    for (int i = 0; i < 1024; i++) CHECK(block[i] == 0.0f);
    printf("ok before_go_the_producer_delivers_silence_not_samples\n");
}

static void go_is_stamped_before_anything_else_happens() {
    PocSource s; arm_without_go(&s);
    const std::uint64_t t = handle_go(&s);
    CHECK(t != 0);
    CHECK(s.go_ns == t);
    printf("ok go_is_stamped_before_anything_else_happens\n");
}
```

- [ ] **Step 2: Run to verify they fail**

Expected: FAIL, `handle_go` no existe

- [ ] **Step 3: Implement**

El sello es la primera línea del manejador, antes de tocar el lector. `/pause` y `/seek` existen para
las preguntas baratas y comparten el mismo camino.

- [ ] **Step 4: Run tests y comprobar en vivo**

Run: `curl http://127.0.0.1:42839/go` con OBS levantado.
Expected: devuelve `go_ns`, y empieza a sonar.

- [ ] **Step 5: Commit**

```bash
git add poc/src/plugin-main.cpp poc/src/poc_audio_source.cpp poc/tests/
git commit -m "feat(poc): /go, /stop, /pause and /seek, with the GO instant sealed"
```

---

### Task 8: Medir B1, B2, B3 y B4

**Files:**
- Create: `poc/tools/probe_latency.py` (dispara N veces y recoge las parejas GO / primer sonido)
- Modify: `poc/tools/run_take.ps1` (pasar `SPECTRA_POC_DEVICE` y `SPECTRA_POC_EXCLUSIVE`)
- Modify: `docs/poc-resultados.md`

- [ ] **Step 1: B1 — la deriva**

Corrida de 10 min con el dispositivo mandando. `analyze_trace.py` da la pendiente en ms/min y la
mediana por ventanas; del log salen los recuentos de `adding N milliseconds` y `Restarting source
audio`. **Esas líneas son parte del resultado**, no un fallo de la toma; solo la invalidan si
aparecen antes de arrancar la reproducción.

- [ ] **Step 2: B2 — los clicks, cuatro tomas de 30 s**

Dos por nuestra salida compartida y dos por el monitoring de OBS, alternadas, mismo endpoint, una
sola cadena abierta en cada una. Contar con el detector de `probe_loop_seam_audible.py`. Validar cada
toma contra su suelo antes de contar.

- [ ] **Step 3: B3 — la latencia, dos profundidades**

10 disparos por cadena y por profundidad, con `material-48000-burst.wav`. Publicar mediana y
dispersión **con la profundidad de búfer al lado**, y el formato negociado.

- [ ] **Step 4: B4 — el exclusivo**

Según lo que dijera Task 4. Si el loopback está sordo: latencia por `GetStreamLatency` más el búfer,
declarada **como modelo y no como observación**, y confirmación de oído del usuario.

- [ ] **Step 5: Escribir los resultados y commit**

En `docs/poc-resultados.md`, sección de la quinta ronda, junto a la pregunta 1.

```bash
git add docs/poc-resultados.md poc/tools/probe_latency.py poc/tools/run_take.ps1
git commit -m "docs(poc): round 5 question 2 measured, own device output and GO latency"
```

---

### Task 9: El grifo de la derivación en float

Hoy cuantiza a int16 (`v * 32768`). Con material de 24 bits, D2 compararía dos cuantizaciones y
saldría "exacta" sin serlo. Se ensancha antes de tocar el streaming, porque D2 se apoya en él.

**Files:**
- Modify: `poc/src/poc_audio_source.cpp`
- Modify: `poc/tools/compare_derived.py`, `poc/tools/expected_loop.py`
- Test: `poc/tools/test_compare_derived.py`

- [ ] **Step 1: Write the failing test**

```python
def test_a_float_derivation_compares_exactly_against_a_24_bit_source():
    # The int16 tap could not tell an exact 24-bit loop from a quantised one:
    # both sides went through the same rounding and always agreed.
    make_source_24bit(src, rate=48000)
    write_float_derivation(der, expected_concat(src, 1000, 3000, 3))
    assert compare(der, src, 1000, 3000, 3).exact
```

- [ ] **Step 2: Run to verify it fails**

Run: `cd poc/tools && python test_compare_derived.py`
Expected: FAIL, `_read` solo entiende `array("h")`

- [ ] **Step 3: Implement**

El grifo escribe wav IEEE float (formato 3, 32 bits) y `_read` devuelve floats para ese formato y
enteros normalizados para los demás, de modo que las tomas de int16 ya hechas siguen comparándose
igual.

- [ ] **Step 4: Run tests**

Run: `python test_compare_derived.py` y `python test_expected_loop.py`
Expected: PASS los dos, incluidos los casos viejos de int16

- [ ] **Step 5: Commit**

```bash
git add poc/src/poc_audio_source.cpp poc/tools/compare_derived.py poc/tools/expected_loop.py poc/tools/test_compare_derived.py
git commit -m "feat(poc): float derivation tap, so 24-bit material can be judged"
```

---

### Task 10: El lector de streaming

**Files:**
- Create: `poc/src/streaming_file.h`, `poc/src/streaming_file.cpp`
- Create: `poc/tests/test_streaming_file.cpp`

**Interfaces:**
- Produces:
  ```cpp
  class StreamingFile {
  public:
      bool open(const char* path, std::size_t loop_start, std::size_t loop_end,
                std::size_t ring_frames, std::size_t preroll_frames);
      std::size_t fill(float* out, std::size_t n);   // misma firma que LoopReader::fill
      std::size_t loops_done() const;
      std::size_t ring_bytes() const;                // declarado, para D4
      bool underran() const;
  };
  ```

- [ ] **Step 1: Write the failing tests**

```cpp
static void the_streamed_region_matches_the_in_memory_one_sample_for_sample() {
    DecodedFile f; decode_to_ram(material, f);
    LoopReader ram(f.samples.data(), f.samples.size(), ls, le);
    StreamingFile disk; disk.open(material, ls, le, 8192, 4096);
    std::vector<float> a(50000), b(50000);
    ram.fill(a.data(), a.size());
    disk.fill(b.data(), b.size());
    CHECK(memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
    printf("ok the_streamed_region_matches_the_in_memory_one_sample_for_sample\n");
}

static void a_seam_landing_mid_ring_is_still_seamless() {
    // The case that decides it. A ring whose size divides the region evenly puts
    // every seam on a ring boundary, and a reader that only ever gets that case
    // looks correct while being wrong.
    const std::size_t ring = 8192;
    const std::size_t le2 = ls + ring + ring / 3;      // region deliberately not a
                                                       // whole number of rings
    StreamingFile disk; disk.open(material, ls, le2, ring, 4096);
    std::vector<float> out(ring * 6);
    disk.fill(out.data(), out.size());
    CHECK(disk.loops_done() >= 2);
    CHECK(!disk.underran());
    CHECK(matches_expected_concat(out, material, ls, le2));
    printf("ok a_seam_landing_mid_ring_is_still_seamless\n");
}

static void a_region_shorter_than_the_ring_still_loops() {
    StreamingFile disk; disk.open(material, ls, ls + 500, 8192, 4096);
    std::vector<float> out(4000);
    disk.fill(out.data(), out.size());
    CHECK(disk.loops_done() == 7);      // 4000 / 500, minus the partial turn
    CHECK(!disk.underran());
    printf("ok a_region_shorter_than_the_ring_still_loops\n");
}

static void memory_is_the_declared_ring_and_not_the_file() {
    StreamingFile disk; disk.open(material, ls, le, 8192, 4096);
    CHECK(disk.ring_bytes() == 8192 * sizeof(float));
    printf("ok memory_is_the_declared_ring_and_not_the_file\n");
}
```

- [ ] **Step 2: Run to verify they fail**

Expected: FAIL, `StreamingFile` no existe

- [ ] **Step 3: Implement**

Hilo de disco que decodifica por delante y rellena el anillo; `fill` consume del anillo y **nunca
bloquea**: si no hay datos, rellena con ceros y levanta `underran()`, que es un fallo declarado y no
un silencio disimulado. El bucle se resuelve en el dominio del archivo, igual que `LoopReader`: la
costura cae dentro de un bloque y no entre dos.

- [ ] **Step 4: Run tests**

Run: `poc-decode-tests.exe` con `POC_MATERIAL_DIR` puesto
Expected: PASS los cuatro

- [ ] **Step 5: Commit**

```bash
git add poc/src/streaming_file.h poc/src/streaming_file.cpp poc/tests/test_streaming_file.cpp
git commit -m "feat(poc): streaming reader with a bounded ring, behind the LoopReader interface"
```

---

### Task 11: El material de la matriz de formatos

**Files:**
- Modify: `poc/tools/make_material.py`
- Test: `poc/tools/test_make_material.py`

- [ ] **Step 1: Write the failing tests**

```python
def test_the_24_bit_wav_keeps_its_width():
    make_material.make_plain_24("material-48000-24bit.wav", 48000, 20000)
    with wave.open("material-48000-24bit.wav") as w:
        assert w.getsampwidth() == 3

def test_the_flac_decodes_back_to_the_same_samples():
    # Lossless, so unlike the mp3 row this one must be sample-identical.
    make_material.make_flac("material-48000.flac", "material-48000-plain.wav")
    assert decoded_samples("material-48000.flac") == decoded_samples("material-48000-plain.wav")
```

- [ ] **Step 2: Run to verify they fail**

Run: `cd poc/tools && python test_make_material.py`
Expected: FAIL

- [ ] **Step 3: Implement**

`make_plain_24` escribe con `setsampwidth(3)`; `make_flac` llama a `ffmpeg -i <wav> <flac>`, igual que
la fila de mp3 que ya existe.

- [ ] **Step 4: Run tests y regenerar**

Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add poc/tools/make_material.py poc/tools/test_make_material.py
git commit -m "feat(poc): 24-bit and flac material for the format matrix"
```

---

### Task 12: Medir D1, D2, D3 y D4, y la corrida larga

**Files:**
- Modify: `docs/poc-resultados.md`

- [ ] **Step 1: Corridas cortas con derivación**

Sobre el **productor de la ronda 4**, no el nuevo: la única variable tiene que ser RAM contra disco.
D1 con el detector de transitorios, D2 con `compare_derived.py`, D3 con `locate_marks.py`.

- [ ] **Step 2: La matriz de formatos**

wav 48000, wav 44100 (remuestrea en cada vuelta, que es el caso real), wav 24 bits, flac, mp3. D2 se
juzga con el grifo en float; para el mp3 sigue valiendo lo de la cuarta ronda: desplazamiento 0 pero
no exactitud de muestra, porque el ruido del códec no es desalineación.

- [ ] **Step 3: La corrida larga, 2-3 horas**

**Sin derivación**: escribe 97 KB/s, o sea ~1 GB en tres horas. Registro: traza, log y el conjunto de
trabajo del proceso muestreado cada minuto. Criterio de D4: anillo del tamaño declarado, y sin
crecimiento sostenido del conjunto de trabajo entre la primera y la última hora.

- [ ] **Step 4: Escribir resultados y commit**

```bash
git add docs/poc-resultados.md
git commit -m "docs(poc): round 5 question 3 measured, streaming from disk"
```

---

### Task 13: Las preguntas baratas

**Files:**
- Modify: `docs/poc-resultados.md`

- [ ] **Step 1: Retrigger y salto mientras suena**

`/go` sobre una cue ya sonando, y `/seek` a mitad de región. Todo el defecto que abrió esta vía nació
de un reinicio: lo que se cuenta son transitorios y si la posición aterriza donde se pidió.

- [ ] **Step 2: Pausa y resume**

Con ancla más número de bloque, una pausa deja hueco y hay que reanclar — el mismo error que comete
OBS al reanclar `base_ts`. Comprobar que al reanudar no hay salto de marca ni hueco audible.

- [ ] **Step 3: Escribir resultados y commit**

```bash
git add docs/poc-resultados.md
git commit -m "docs(poc): retrigger, seek and pause on the own engine"
```

---

### Task 14: Cerrar la ronda

**Files:**
- Modify: `state.md`

- [ ] **Step 1: Actualizar `state.md`**

Entrada en History con lo que salió, y **sacar de TODO** la entrada de la quinta ronda: un TODO se
cierra saliendo de la sección, no marcándose. Lo que quede sin responder se queda como TODO nuevo,
con su puntero.

- [ ] **Step 2: Commit**

```bash
git add state.md
git commit -m "docs(state): round 5 of the PoC closed"
```

---

## Autorrevisión

**Cobertura del spec**: B1 → Tasks 2, 6, 8. B2 → Tasks 1, 3, 8. B3 → Tasks 1, 5, 7, 8. B4 → Tasks 3,
4, 8. D1-D3 → Tasks 9, 10, 12. D4 → Tasks 10, 12. Un solo binario tres productores → Task 6.
Preguntas baratas → Tasks 11, 12, 13. El obstáculo del exclusivo → Task 4, que va antes de todo lo
que se apoya en él.

**Lo que el plan añade al spec y no estaba**: que el material del banco dejó de ser reproducible en
s109 (Task 1). Se descubrió leyendo `make_material.py` contra los archivos que hay en el disco.

**Decisión que el spec dejaba abierta y aquí queda cerrada**: el grifo de la derivación **se ensancha
a float** (Task 9) en vez de declarar D2 no aplicable para 24 bits.

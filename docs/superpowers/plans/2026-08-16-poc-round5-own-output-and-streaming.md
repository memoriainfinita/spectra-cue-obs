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
- **Ninguna toma vale contra un dll que no sea el de la compilación en curso.** Antes de cada tanda
  de medición: comparar sha256 del construido con el desplegado, y la fecha del desplegado con la
  del `.cpp` más reciente. Una sesión entera se midió con un plugin que ni siquiera cargaba (s109)
- **Antes de cada commit, todas las suites, con `poc/tools/run_tests.ps1`** (s113). Compila, genera
  el material si falta, corre los ejecutables de C++ y `pytest`, y sale distinto de cero si alguno
  falla. Un ejecutable por dominio, porque cada archivo de test aquí tiene su propio `main`:
  `poc-tests`, `poc-decode-tests`, `poc-wasapi-tests`, `poc-loopback-tests`, `poc-producer-tests`,
  `poc-transport-tests`, más los `test_*.py` de `poc/tools`. **Al añadir una suite hay que añadirla
  al runner**: la de `producer` ya se quedó fuera una vez y el verde salió parcial
- **Nada se sobreescribe sin archivar.** El material del banco es la evidencia de lo ya medido: antes
  de regenerarlo, copia con fecha al lado

---

### Task 1: El material del banco vuelve a ser reproducible

`docs/archive/poc-resultados.md` afirma que el material lo reproduce `make_material.py`, y **no es cierto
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

def test_the_quiet_plain_keeps_the_amplitude_that_was_measured_with():
    # 8000, measured on the file s109 recorded the second-device replica with.
    # That is -12.3 dBFS of full scale, which is what "-12 dBFS" meant there --
    # not 12 dB under the other material, which would be 5024 and would make
    # this generator produce a file that is not the one already measured.
    make_material.make_plain(p, 48000, 8000)
    assert max(read_samples(p)) == 8000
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

- [ ] **Step 4: Run tests, y comprobar que reproduce lo ya medido**

Expected: PASS.

Archivar primero, porque estos archivos son la evidencia de A2 y de su réplica:

```powershell
Copy-Item material-48000-plain.wav material-48000-plain.wav.s109.bak
Copy-Item material-48000-plain-quiet.wav material-48000-plain-quiet.wav.s109.bak
```

Regenerar con `python make_material.py` y comparar byte a byte con `fc /b` contra los `.s109.bak`.

**Si difieren, el guion no reproduce lo que se midió y el que manda es el archivo, no el guion**:
restaurar desde el backup, averiguar en qué difiere el generador, y arreglar el generador. Publicar
un material distinto bajo el mismo nombre invalidaría en silencio la comparación con la cuarta
ronda. Datos verificados hoy, contra los que tiene que cuadrar: 240000 muestras, 48000 Hz, 16 bits,
pico 20000 el normal y 8000 el silencioso, y los dos exactamente periódicos cada 100 muestras.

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

def test_a_fourth_column_does_not_empty_the_report():
    # Task 6 adds the delivered frame count as a fourth column. The parser
    # requires exactly three fields today, so every line would be skipped and
    # the report would come back "empty" -- which reads as a dead clock thread,
    # not as a parser that stopped matching.
    path = write_raw("0 1000 500000 1024\n1 1021 500000 512\n")
    assert analyze(path).blocks == 2

def test_one_spike_does_not_create_a_slope():
    # Lateness is spikes; drift is a line. Least squares over the whole run,
    # not a difference of two window medians, is what tells them apart.
    lags = [1000] * 3000
    lags[1500] = 150000000        # a 150 ms stall, the size measured with N=8
    path = write_trace(list(enumerate(lags)))
    assert abs(analyze(path).slope_ms_per_min) < 0.05
```

**Corregido al ejecutar (s113).** El test de arriba pone el pico en `lags[1500]` de 3000, el centro
exacto, que es el único punto donde su palanca es nula: pasaba por construcción. Y el ajuste crudo
del paso 3 **no sobrevive a las trazas reales**: da −3,06 ms/min sobre las de N=8 de s111, que no
derivan, y un cristal a 50 ppm son 3 ms/min — el ruido quedaba justo encima de la única cifra que B1
produce. Lo implementado es mínimos cuadrados **sobre las medianas de ventanas de 500 bloques**: la
misma deriva sintética de 1 ms/min sigue leyéndose 1,0002, y las trazas de s111 bajan a +0,0012
(N=1), +0,0575 (N=4) y −0,3148 (N=8). El test camina el pico por toda la corrida, y hay uno nuevo
con la densidad de picos medida en esas trazas (37% al principio, 19% al final).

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

Y el parser pasa de `len(parts) == 3` a `len(parts) >= 3`, tomando los tres primeros campos.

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
- Create: `poc/tests/test_wasapi_format.cpp`
- Create: `poc/tests/wasapi_manual.cpp` (ejecutable de consola, fuera de OBS)
- Modify: `poc/CMakeLists.txt` — `wasapi_output.cpp` al `target_sources` del plugin;
  `test_wasapi_format.cpp` a `poc-tests`; ejecutable nuevo `wasapi-manual` con
  `wasapi_manual.cpp wasapi_output.cpp decode_to_ram.cpp` y FFmpeg, **sin libobs**; `ole32` y `avrt`
  a los que usen WASAPI

**Lo que el plugin y los tests pueden enlazar, que no es lo mismo.** `poc-tests` no enlaza libobs ni
FFmpeg, y `poc-decode-tests` enlaza FFmpeg pero tampoco libobs: es deliberado, para que un defecto
del dominio de muestras se vea sin lanzar OBS. Cualquier pieza nueva cuyo núcleo haya que probar
**no puede llamar a libobs**, o arrastra el enlace entero al ejecutable de tests.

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

Cuatro reglas antes del código, las cuatro leídas en las fuentes de OBS o medidas aquí:

1. **En compartido, el formato es el de mezcla y punto.** Se abre con `GetMixFormat` y **nunca** con
   `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM`: dejar que Windows remuestree metería su conversor entre
   nuestra costura y el dispositivo, y B2 estaría contando transitorios del remuestreador de
   Windows. Si la tasa de mezcla no es 48000, remuestreamos nosotros con el `Resampler` que ya
   existe, que además cruza la costura con estado continuo. Es lo mismo que hace el monitoring de
   OBS (`libobs/audio-monitoring/win32/wasapi-output.c:191`).
2. **El material es mono y el dispositivo casi seguro no.** `write()` duplica la muestra a los N
   canales negociados. Sin eso sonaría por un solo canal, y el nivel grabado no sería comparable con
   ninguna toma anterior.
3. **Los búferes se dimensionan después de abrir, no antes.** El productor de la ronda 4 tiene
   `block` y `raw` a tamaño de 1024 muestras; el dispositivo puede pedir más de una vez. Se
   redimensionan con `buffer_frames()` tras `open()`, o se escribe fuera del vector.
4. **MMCSS es un mando y hay que declararlo.** El hilo de audio de OBS ya se registra con
   `AvSetMmThreadCharacteristics(L"Audio")` (`libobs/media-io/audio-io.c:209`), así que la cadena de
   monitoring contra la que se compara **ya corre con prioridad de audio**. Si el nuestro se
   registrase como `"Pro Audio"`, B2 mediría la diferencia de clase y se la atribuiría a la salida
   propia. Por defecto, `"Audio"`, la misma clase; la comparación de `"Pro Audio"` contra `"Audio"`
   es una toma aparte y se escribe como lo que es. No es teórico: s104 midió que subir la prioridad
   del proceso baja los clicks de 9 a 1.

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

- [ ] **Step 6: Corregir el comentario falso de `CMakeLists.txt`**

`poc/CMakeLists.txt:42-45` dice que `winmm` está ahí porque la granularidad por defecto del
planificador es ~15,6 ms y el hilo de reloj tiene que subirla. **Libobs ya la sube en su `DllMain`**
(`platform-windows.c:785`), así que la razón escrita no es la razón. Es el mismo comentario falso que
ya se corrigió en `poc_audio_source.cpp`, y el criterio del proyecto es que un comentario tenga
origen o no esté.

- [ ] **Step 7: Commit**

```bash
git add poc/src/wasapi_output.h poc/src/wasapi_output.cpp poc/tests/wasapi_manual.cpp poc/tests/test_wasapi_format.cpp poc/CMakeLists.txt
git commit -m "feat(poc): WASAPI render client, shared and exclusive, with format negotiation"
```

---

### Task 4: La sonda de latencia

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
      // Pico observado entre start() y arm_expectation(): el suelo DE ESTA toma.
      // El umbral se fija contra el, no contra un numero escrito a mano: el suelo
      // depende del endpoint (mediana 135 por Synaptics y 19 por HDMI en la ronda 4).
      float floor_peak() const;
      void arm_expectation();      // cierra la ventana de suelo y empieza a buscar
      void stop();
  };
  std::uint64_t qpc100_to_ns(std::uint64_t qpc100);
  ```
- **El formato de la captura no se elige**: el loopback en compartido entrega el formato de mezcla
  del motor (`GetMixFormat`), normalmente float32 pero no garantizado. Si no es float, se convierte
  antes de comparar con el umbral, o el umbral significa otra cosa según el endpoint.
- **La sonda convierte el QPC ella misma y no llama a `os_gettime_ns`.** `poc-tests` no enlaza
  libobs, y una sola llamada arrastraría el enlace entero al ejecutable de tests. Se replica la
  fórmula exacta de OBS —`QueryPerformanceCounter * 1000000000 / QueryPerformanceFrequency`,
  `libobs/util/platform-windows.c`—, que es lo que hace comparables el sello del GO y el del sonido.
  **Ese es el supuesto que sostiene B3**: si algún día OBS cambia de reloj, B3 miente en silencio.
  El test de `qpc100_to_ns` es el que lo fija por escrito.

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

### Task 5: Verificar el obstáculo antes de construir encima

El spec lo da por conocido y **no por verificado**: si la captura por loopback no oye un flujo
exclusivo, la sonda de B2 grabaría silencio y se leería como cero clicks. Un aprobado falso.

Va **después** de la sonda y no antes, porque verificarlo necesita capturar: sin `LoopbackProbe` no
hay con qué escuchar. Y va **antes** que todo lo que se apoya en ello.

**Files:**
- Modify: `poc/tests/wasapi_manual.cpp` (modo `loopback`, sobre `LoopbackProbe`)
- Create: `poc/tools/verify_exclusive_deafness.md` (el resultado, con su método)

**Interfaces:**
- Consumes: `WasapiOutput` (Task 3), `LoopbackProbe` (Task 4)

- [ ] **Step 1: El modo `loopback` del arnés**

`wasapi_manual.exe loopback <device_id> <segundos> <salida.wav>`: abre `LoopbackProbe` sobre el
endpoint, vuelca lo capturado a wav e imprime el pico. Sin OBS: esta comprobación no lo necesita, y
meterlo añadiría su cadena de monitoring a una pregunta que no va de eso.

- [ ] **Step 2: La toma de exclusivo**

Dos procesos: `wasapi_manual.exe <synaptics> exclusive` reproduciendo
`material-48000-plain.wav`, y `wasapi_manual.exe loopback <synaptics> 10 excl.wav`.

- [ ] **Step 3: El control, que es lo que hace válida la toma**

La misma pareja en **compartido**, en la misma tanda. Si el loopback tampoco oyera el compartido, la
sonda está rota y no se ha aprendido nada del exclusivo: sin este control, "no se oye" no distingue
entre las dos cosas.

Expected: compartido con pico claro sobre el suelo, exclusivo mudo.

- [ ] **Step 4: Escribir el resultado**

En `verify_exclusive_deafness.md`: los dos picos, el suelo de cada toma, el formato negociado en cada
modo y la conclusión. Si el exclusivo **sí** se oyera, B4 deja de ser un modelo y pasa a medirse
igual que B2: escribirlo ahí y corregir el spec en la misma tarea.

- [ ] **Step 5: Commit**

```bash
git add poc/tests/wasapi_manual.cpp poc/tools/verify_exclusive_deafness.md
git commit -m "docs(poc): verify whether loopback capture can hear an exclusive stream"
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

El productor entero necesita dispositivo, pero las dos reglas que deciden sí se prueban offline.

**El dispositivo no pide 1024 tramas.** En compartido, `writable_frames()` es
`buffer_frames - GetCurrentPadding()` y cambia en cada evento; en exclusivo es el búfer entero, que
sale del periodo del dispositivo y tampoco es 1024. El productor de la ronda 4 entrega bloques fijos
y estampa `ancla + nº de bloque × periodo de bloque`. **Con tramas variables esa fórmula miente**, y
miente justo en la columna con la que se mide B1: la separación entre marca y reloj crecería por
contar mal las tramas y se leería como deriva del cristal. La marca pasa a salir de las **tramas
acumuladas**, que con bloques fijos da exactamente lo mismo de hoy.

```cpp
static void the_same_samples_go_to_the_device_and_to_obs() {
    FakeDevice dev; FakeSink obs;
    produce(&dev, &obs, reader, 512);      // NOT 1024: the device sets the size
    CHECK(dev.frames == 512);
    CHECK(obs.frames == 512);
    CHECK(memcmp(dev.data, obs.data, 512 * sizeof(float)) == 0);
    printf("ok the_same_samples_go_to_the_device_and_to_obs\n");
}

static void the_timestamp_counts_frames_not_blocks() {
    // Anchor plus accumulated frames at the nominal rate, even though the device
    // asks at its own crystal's pace. That divergence IS the B1 measurement;
    // stamping from the wall clock would hide the very thing being measured.
    // Counting blocks instead of frames would ALSO look like drift as soon as
    // the device stops asking for 1024 at a time, which it does.
    CHECK(stamp_for(1000, 0, 48000) == 1000);
    CHECK(stamp_for(1000, 1024, 48000) == 1000 + 21333333);
    CHECK(stamp_for(1000, 512, 48000) == 1000 + 10666666);
    printf("ok the_timestamp_counts_frames_not_blocks\n");
}

static void an_odd_frame_count_does_not_accumulate_rounding() {
    // 480 frames is 10 ms exactly; 100 of them must land on 1 s, not near it.
    std::uint64_t t = 0;
    for (int i = 0; i < 100; i++) t = stamp_for(0, 480 * (i + 1), 48000);
    CHECK(t == 1000000000ULL);
    printf("ok an_odd_frame_count_does_not_accumulate_rounding\n");
}
```

`stamp_for(anchor, frames, rate)` calcula `anchor + frames * 1000000000 / rate` en enteros de 64
bits, sin acumular por pasos: acumular redondeos por bloque es otra deriva falsa. La traza gana una
columna con las tramas entregadas, y `analyze_trace.py` sigue leyendo la tercera columna como hasta
ahora.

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

- [ ] **Step 5: La puerta de no-regresión, que es lo que protege la pregunta 1**

Esta tarea reescribe el camino que produjo los números de la pregunta 1: `clock_thread` deja de
entregar por su cuenta y pasa por `produce()`. Una regresión ahí invalidaría en silencio la
comparación con todo lo medido antes.

Run: `poc/tools/run_take.ps1 -Instances 1 -Label r5-n1-regress -Seconds 150`, **sin**
`SPECTRA_POC_DEVICE`.
Expected: `bounded`, mediana del orden de 0,007 ms, ~7076 bloques en 151 s, y cero
`Restarting source audio` — las cifras que dio hoy. Si no cuadran, el refactor cambió el
comportamiento y hay que arreglarlo antes de seguir, no después de medir B1.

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
- Produces: variable de entorno `SPECTRA_POC_ARMED=1`

**Arrancar en silencio a la espera de un GO es opcional y por defecto está apagado.** Con
`SPECTRA_POC_ARMED` sin poner, la fuente arranca sola como hasta hoy. Sin esa puerta, toda toma
anterior dejaría de ser comparable: las de la ronda 4 y las de la pregunta 1 miden una fuente que ya
está sonando cuando OBS termina de cargar, y una que espera disparo no mide lo mismo.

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

static void without_the_arm_flag_the_source_plays_from_the_start() {
    // The default path must stay exactly as round 4 measured it, or nothing
    // taken before this task can be compared with anything taken after it.
    PocSource s; create_without_arm(&s);
    float block[1024];
    produce_into(&s, block, 1024);
    CHECK(!all_zero(block, 1024));
    printf("ok without_the_arm_flag_the_source_plays_from_the_start\n");
}
```

El sello vive en un `std::atomic<std::uint64_t>`: lo escribe el hilo de Qt, que es donde corre el
servidor HTTP, y lo lee el hilo productor. El salto entre los dos hilos es latencia real y cuenta
dentro de la cifra.

**La pausa no es parar el flujo, y eso hay que implementarlo aquí y no en la tarea que la mide.** Con
el dispositivo mandando, el cliente sigue pidiendo tramas: pausar es entregar silencio.

**Corregido al implementar (s113): reanclar al reanudar contaría la pausa dos veces.** El plan pedía
reanclar porque la marca sale de tramas acumuladas; pero las tramas de silencio de la pausa **también
se entregan y también cuentan**, así que la marca sigue el reloj de pared por sí sola. Lo que hace
falta son **dos contadores**: tramas entregadas, que mandan la marca y avanzan siempre, y el cursor
del lector, que solo avanza mientras suena. El error de OBS es precisamente confundirlos y reanclar
`base_ts` en `reset_ts()`. Los tests afirman ahora la propiedad —tras una pausa de dos segundos la
marca está en el reloj de pared, y el cursor no se ha movido— y no el mecanismo.

```cpp
static void resume_re_anchors_instead_of_carrying_the_pause_forward() {
    PocSource s; arm_and_go(&s);
    produce_frames(&s, 1024);
    handle_pause(&s);
    advance_wall_clock(&s, 2000000000ULL);   // two seconds paused
    handle_resume(&s);
    const std::uint64_t ts = next_stamp(&s);
    // The stamp after resume tracks the wall clock, it does not sit two seconds
    // in the past carrying the pause with it.
    CHECK(near(ts, s.fake_now, 1000000ULL));
    printf("ok resume_re_anchors_instead_of_carrying_the_pause_forward\n");
}

static void pause_delivers_silence_and_does_not_advance_the_reader() {
    PocSource s; arm_and_go(&s);
    handle_pause(&s);
    float block[1024];
    const std::size_t before = reader_cursor(&s);
    produce_into(&s, block, 1024);
    CHECK(all_zero(block, 1024));
    CHECK(reader_cursor(&s) == before);
    printf("ok pause_delivers_silence_and_does_not_advance_the_reader\n");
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
- Modify: `docs/archive/poc-resultados.md`

- [ ] **Step 1: B1 — la deriva**

Corrida de 10 min con el dispositivo mandando. `analyze_trace.py` da la pendiente en ms/min y la
mediana por ventanas; del log salen los recuentos de `adding N milliseconds` y `Restarting source
audio`. **Esas líneas son parte del resultado**, no un fallo de la toma; solo la invalidan si
aparecen antes de arrancar la reproducción.

- [ ] **Step 2: B2 — los clicks, cuatro tomas de 30 s**

Dos por nuestra salida compartida y dos por el monitoring de OBS, **alternadas** —A, B, A, B, no dos
y dos—, mismo endpoint, una sola cadena abierta en cada una: en la nuestra, monitoring de OBS a
`NONE`; en la de OBS, `SPECTRA_POC_DEVICE` sin poner.

Graba `record_poc.py`, que ya crea el `wasapi_output_capture` sobre el endpoint explícito y usa la
grabación de OBS. Sirve para las dos cadenas porque captura **el dispositivo**, no la mezcla: es
justo lo que hace falta para ver lo que sale por él.

Validar cada toma contra su propio suelo **antes** de contar: una toma cuyo pico no despegue del
suelo es un fallo, no un cero.

**Regla de decisión, escrita antes de mirar los números**: si nuestra cadena da 0 en las dos tomas y
el monitoring da 1-2 por 30 s, independizarse compra el residuo. Si las dos dan lo mismo dentro de
±1, no lo compra **en este eje**, y la razón para salir de OBS tendrá que venir de otro sitio.

- [ ] **Step 3: B3 — la latencia, dos profundidades**

10 disparos por cadena y por profundidad, con `material-48000-burst.wav`. Publicar mediana y
dispersión **con la profundidad de búfer al lado**, y el formato negociado.

**La profundidad de la cadena de OBS no es un mando nuestro y ya está leída**: su monitoring pide
`Initialize(..., AUDCLNT_SHAREMODE_SHARED, 0, 10000000, 0, wfex, NULL)`, o sea **un búfer de un
segundo**, en formato de mezcla y **sin evento**
(`libobs/audio-monitoring/win32/wasapi-output.c:197`). Es la referencia contra la que se lee nuestra
cifra, y explica de antemano por qué las dos pueden salir muy distintas sin que ninguna esté mal
medida.

- [ ] **Step 4: B4 — el exclusivo**

Según lo que dijera la Task 5. Si el loopback está sordo: latencia por `GetStreamLatency` más el búfer,
declarada **como modelo y no como observación**, y confirmación de oído del usuario.

- [ ] **Step 5: Escribir los resultados y commit**

En `docs/archive/poc-resultados.md`, sección de la quinta ronda, junto a la pregunta 1.

```bash
git add docs/archive/poc-resultados.md poc/tools/probe_latency.py poc/tools/run_take.ps1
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

El grifo escribe wav IEEE float (formato 3, 32 bits). `_read` devuelve **siempre float normalizado**:
tal cual si el wav ya es float, dividido por 32768 si es de 16 bits y por 8388608 si es de 24. Sin
esa regla escrita, comparar una derivación en float contra un origen entero da desigual en todas las
muestras y D2 fallaría por la unidad, no por el contenido.

La comparación sigue siendo exacta y no aproximada: un entero de 24 bits cabe sin pérdida en la
mantisa de 24 bits de un float32, así que `==` sigue valiendo y no hace falta tolerancia. Para 32
bits enteros dejaría de ser cierto, y no hay material de 32 bits en la matriz.

Las tomas de int16 ya hechas siguen comparándose igual: las dos partes se normalizan por el mismo
divisor.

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
- Modify: `poc/CMakeLists.txt` — `streaming_file.cpp` al `target_sources` del plugin, y
  `test_streaming_file.cpp` + `streaming_file.cpp` al ejecutable `poc-decode-tests`, que es el que ya
  enlaza FFmpeg y no libobs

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
    // The region starts at 0 on purpose. With a region at ls=48000 the reader
    // plays the whole lead-in first -- 48000 samples -- and a 4000-sample fill
    // would cross no seam at all, so an assertion on loops_done would be
    // counting the lead-in, not the loop.
    StreamingFile disk; disk.open(material, 0, 500, 8192, 4096);
    std::vector<float> out(4000);
    disk.fill(out.data(), out.size());
    CHECK(disk.loops_done() == 7);   // crossings at 500, 1000 ... 3500; 4000 is not reached
    CHECK(!disk.underran());
    printf("ok a_region_shorter_than_the_ring_still_loops\n");
}

static void memory_is_the_declared_ring_and_not_the_file() {
    StreamingFile disk; disk.open(material, ls, le, 8192, 4096);
    CHECK(disk.ring_bytes() == 8192 * sizeof(float));
    printf("ok memory_is_the_declared_ring_and_not_the_file\n");
}

static void fill_before_the_preroll_is_ready_does_not_hand_out_zeros() {
    // open() returns once preroll_frames are in the ring. Without that, the
    // first GO of every cue would underrun by construction and the whole
    // measurement would be about disk latency instead of the loop.
    StreamingFile disk;
    CHECK(disk.open(material, ls, le, 8192, 4096));
    std::vector<float> out(4096);
    disk.fill(out.data(), out.size());
    CHECK(!disk.underran());
    CHECK(!all_zero(out.data(), out.size()));
    printf("ok fill_before_the_preroll_is_ready_does_not_hand_out_zeros\n");
}
```

`matches_expected_concat(out, path, ls, le)` es el equivalente en C++ de `expected_loop.py`: decodifica
el archivo a RAM y compara contra la concatenación de la región. Vive en el propio archivo de tests.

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
- Modify: `poc/src/decode_to_ram.cpp`
- Test: `poc/tools/test_make_material.py`, `poc/tests/test_decode_to_ram.cpp`

- [ ] **Step 0: La mina que hay que desactivar antes de meter formatos nuevos**

`sample_at` (`decode_to_ram.cpp:18-28`) tiene un `default: return 0.0f`, y `decode_to_ram` devuelve
`true` mientras el vector no esté vacío. Un formato de muestra no contemplado no falla: **decodifica
silencio y lo declara correcto**. Con wav de 16 bits y mp3 nunca se llegó ahí; la matriz de formatos
es justo lo que lo puede pisar. Y una toma muda con un origen mudo compararía silencio contra
silencio y saldría **exacta**.

```cpp
static void an_unhandled_sample_format_fails_instead_of_decoding_silence() {
    DecodedFile f;
    CHECK(!decode_to_ram(material_u8_path, f));   // u8 is not in sample_at
    printf("ok an_unhandled_sample_format_fails_instead_of_decoding_silence\n");
}
```

Implementación: `sample_at` pasa a devolver `bool` con la muestra por referencia, o se comprueba
`ctx->sample_fmt` contra la lista aceptada antes del bucle y se sale con `false`. El material `u8`
para el test lo escribe `make_material.py` con `setsampwidth(1)`.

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

`make_flac` llama a `ffmpeg -i <wav> <flac>`, igual que la fila de mp3 que ya existe.

`make_plain_24` no puede usar `array`: **Python no tiene tipo de 24 bits**. Se generan enteros de 32
bits y se empaquetan a mano los tres bytes bajos, en little-endian, y `setsampwidth(3)`:

```python
def make_plain_24(path, rate, amplitude):
    t = tone_set(rate)
    period = rate // t["body"]
    raw = bytearray()
    for i in range(rate * DURATION_MS // 1000):
        v = int(amplitude * math.sin(2 * math.pi * (i % period) / period))
        raw += (v & 0xFFFFFF).to_bytes(3, "little")   # two's complement, low 24 bits
    w = wave.open(path, "w")
    w.setnchannels(1); w.setsampwidth(3); w.setframerate(rate)
    w.writeframes(bytes(raw)); w.close()
```

La amplitud de la fila de 24 bits se escala a su fondo de escala (`amplitude * 256`), o el material
saldría 48 dB por debajo del resto y el suelo de la toma decidiría el recuento en vez del mecanismo.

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
- Modify: `docs/archive/poc-resultados.md`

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

**No cabe en `run_take.ps1`**, que espera en primer plano y con eso agotaría cualquier plazo del
arnés. La corrida larga se monta distinto: lanzar OBS y volver, un muestreador aparte que escribe
`tiempo, working set, CPU` a csv cada minuto, y **leer los resultados al final, sin sondear en
vivo**. Al terminar, comprobar antes que nada que la traza llegó hasta el final: una corrida de tres
horas que murió a los veinte minutos se lee igual de bien y no dice lo mismo.

- [ ] **Step 4: Escribir resultados y commit**

```bash
git add docs/archive/poc-resultados.md
git commit -m "docs(poc): round 5 question 3 measured, streaming from disk"
```

---

### Task 13: Las preguntas baratas

**Files:**
- Modify: `docs/archive/poc-resultados.md`

- [ ] **Step 1: Retrigger y salto mientras suena**

`/go` sobre una cue ya sonando, y `/seek` a mitad de región. Todo el defecto que abrió esta vía nació
de un reinicio: lo que se cuenta son transitorios y si la posición aterriza donde se pidió.

- [ ] **Step 2: Pausa y resume**

Con ancla más número de bloque, una pausa deja hueco y hay que reanclar — el mismo error que comete
OBS al reanclar `base_ts`. Comprobar que al reanudar no hay salto de marca ni hueco audible.

- [ ] **Step 3: Escribir resultados y commit**

```bash
git add docs/archive/poc-resultados.md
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

**Cobertura del spec**: B1 → Tasks 2, 6, 8. B2 → Tasks 1, 3, 8. B3 → Tasks 1, 4, 7, 8. B4 → Tasks 3,
5, 8. D1-D3 → Tasks 9, 10, 12. D4 → Tasks 10, 12. Un solo binario tres productores → Tasks 6 y 7.
Preguntas baratas → Tasks 11, 12, 13. El obstáculo del exclusivo → Task 5, antes de todo lo que se
apoya en él y después de la sonda, que es con lo que se verifica.

**Lo que el plan añade al spec y no estaba**: que el material del banco dejó de ser reproducible en
s109 (Task 1). Se descubrió leyendo `make_material.py` contra los archivos que hay en el disco.

**Decisión que el spec dejaba abierta y aquí queda cerrada**: el grifo de la derivación **se ensancha
a float** (Task 9) en vez de declarar D2 no aplicable para 24 bits.

## Segunda pasada sobre el plan: diez huecos

| # | Hueco | Dónde |
|---|---|---|
| 1 | **La verificación del obstáculo usaba una captura que aún no existía.** Task 4 y Task 5 estaban en el orden inverso a su dependencia | Tasks 4 y 5, intercambiadas |
| 2 | **El dispositivo no pide 1024 tramas**, y la marca se calculaba por número de bloque. Habría producido una separación creciente que se leería como deriva del cristal: un resultado falso en la única cifra que B1 produce | Task 6, marca por tramas acumuladas |
| 3 | La columna nueva de la traza habría vaciado el informe: el parser exige exactamente tres campos, y un informe vacío se lee como hilo de reloj muerto | Task 2, parser tolerante con su test |
| 4 | El arranque a la espera de GO cambiaba el camino por defecto, y con él la comparabilidad de todo lo medido antes | Task 7, `SPECTRA_POC_ARMED` |
| 5 | **La amplitud del material silencioso estaba supuesta.** Medida hoy: 8000, no 5000. El test habría fallado, o peor, habría regenerado un material distinto del que se midió | Task 1 |
| 6 | Regenerar el material sobreescribía la evidencia de A2 sin archivarla, y no se decía qué hacer si difiere | Task 1, backup y regla |
| 7 | El test de región corta contaba mal: con la región en 48000, un relleno de 4000 muestras no cruza ninguna costura y la aserción contaba la entrada, no el bucle | Task 10, región en 0 |
| 8 | Comparar derivación en float contra origen entero daba desigual en todas las muestras por la unidad, no por el contenido | Task 9, regla de normalización |
| 9 | La corrida de tres horas no cabe en un guion que espera en primer plano | Task 12 |
| 10 | B2 no decía con qué se graba ni qué se decide con el resultado | Task 8, `record_poc.py` y regla escrita antes de mirar |

Faltaban además dos reglas transversales, ahora en las restricciones globales: ninguna toma vale
contra un dll cuyo sha no sea el de la compilación en curso, y las tres suites corren antes de cada
commit.

## Tercera pasada: doce huecos más, casi todos por comprobar contra el código

| # | Hueco | Dónde |
|---|---|---|
| 1 | **El monitoring de OBS ya corre en MMCSS clase `"Audio"`** (`media-io/audio-io.c:209`). Nuestro hilo en `"Pro Audio"` habría medido la diferencia de clase y se la habría atribuido a la salida propia | Task 3, regla 4 |
| 2 | **El monitoring de OBS pide un búfer de 1 s y sin evento** (`audio-monitoring/win32/wasapi-output.c:197`). Es la profundidad de referencia de B3 y no estaba escrita | Task 8 |
| 3 | En compartido hay que abrir con el formato de mezcla. Dejar que Windows remuestree con `AUTOCONVERTPCM` habría hecho que B2 contase transitorios del conversor de Windows | Task 3, regla 1 |
| 4 | **Ningún ejecutable de tests enlaza libobs**, a propósito. `LoopbackProbe` llamando a `os_gettime_ns` habría arrastrado el enlace entero; convierte el QPC con la fórmula de OBS | Task 4 |
| 5 | **Los archivos nuevos no estaban en ningún `target_sources`.** No hay `wasapi-manual` sin un ejecutable que lo construya | Tasks 3 y 10 |
| 6 | El material es mono y el dispositivo no: sin duplicar a los canales negociados sonaría por uno solo y el nivel no sería comparable | Task 3, regla 2 |
| 7 | `block` y `raw` están dimensionados a 1024 muestras y el dispositivo puede pedir más: escritura fuera del vector | Task 3, regla 3 |
| 8 | **`decode_to_ram` decodifica silencio y lo declara correcto** si el formato de muestra no está en `sample_at` (`default: return 0.0f`). La matriz de formatos es justo lo que lo pisa, y silencio contra silencio sale **exacto** | Task 11, paso 0 |
| 9 | La pausa se medía en la Task 13 sin que ninguna tarea la implementase, y su parte difícil —reanclar al reanudar— es el mismo error que comete OBS | Task 7 |
| 10 | Nada volvía a correr la toma de la pregunta 1 después de refactorizar el productor que la produjo | Task 6, paso 5 |
| 11 | Python no tiene tipo de 24 bits: `make_plain_24` empaqueta a mano, y escala al fondo de escala de 24 bits o el material sale 48 dB bajo el resto | Task 11 |
| 12 | Task 10 no tocaba `CMakeLists.txt`, así que sus tests no se habrían construido | Task 10 |

Y una afirmación falsa heredada, que el criterio de comentarios del proyecto obliga a corregir: el
comentario de `winmm` en `poc/CMakeLists.txt:42-45` sigue diciendo que la granularidad por defecto
es ~15,6 ms y que por eso el hilo la sube. Libobs ya la sube en su `DllMain`. Se corrige en la
Task 3, que es la que toca ese archivo.

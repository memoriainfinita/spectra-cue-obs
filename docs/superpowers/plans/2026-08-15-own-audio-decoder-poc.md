# PoC de decodificación propia de audio — plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Construir el banco de pruebas que decide si Spectra puede decodificar el audio de una cue por su cuenta y alimentar una fuente de OBS con sus propias muestras, en vez de conducir un `ffmpeg_source`.

**Architecture:** Un plugin de OBS independiente (`spectra-poc`, ya existente en `poc/`) que decodifica un archivo entero a RAM, lo entrega en bloques de 1024 muestras desde un hilo propio con timestamps anclados a `os_gettime_ns()`, y hace el bucle por índice de muestra dentro del bloque. Cada bloque se deriva a un wav antes de entregarlo, para poder separar "lo hacemos mal" de "OBS lo estropea". Cuatro herramientas de Python generan el material y analizan las dos señales.

**Tech Stack:** C++17, libobs 31.1.1 (headers en `poc/.deps`), FFmpeg de obs-deps (avformat, avcodec, avutil, swresample), CMake + Visual Studio 17 2022, Python 3 para material y análisis.

**Spec:** `docs/superpowers/specs/2026-08-15-spectra-own-audio-decoder-poc-design.md`

## Global Constraints

- **No se toca ningún archivo de `core/`, `host/`, `examples/` ni `tools/` del producto.** Todo el trabajo vive en `poc/`, que está fuera del repo. `host/CMakeLists.txt:209-217` se lee como referencia de cómo enlazar FFmpeg; no se modifica.
- **El registro de resultados es `docs/archive/poc-resultados.md`** (sí tracked), como cuarta ronda. `poc/` no lo preserva git.
- Sin nombres de producto de terceros en comentarios de código.
- Comentarios en inglés; conversación y documento de resultados en español.
- Frecuencia de mezcla de OBS: 48000 Hz. Tamaño de bloque: 1024 muestras (`AUDIO_OUTPUT_FRAMES`).
- Región de bucle de referencia en todo el plan: `loop_start` = 1000 ms, `loop_end` = 3000 ms del archivo, 20 vueltas.
- Build del PoC: `cmake --build poc/build_x64 --config RelWithDebInfo`. Salida: `poc/build_x64/RelWithDebInfo/spectra-poc.dll`.
- OBS hay que cerrarlo antes de recopiar el dll (queda bloqueado mientras corre).

---

### Task 1: A0 — reverificar la lectura contra OBS 32.1.1

El razonamiento entero del spec (descartar los caminos 1 y 4 de s107, elegir la vía C) se apoya en código leído del 31.1.1, mientras el OBS instalado es el 32.1.1. Esta tarea va primero porque un resultado rojo obliga a rehacer la tabla antes de medir nada.

**Files:**
- Create: `poc/.deps/obs-studio-32.1.1/` (fuentes descargadas)
- Create: `poc/tools/a0_verify.md` (resultado)

**Interfaces:**
- Produces: veredicto A0 (verde/rojo) por cada una de las siete filas de la tabla "Lo leído en las fuentes de OBS" del spec.

- [ ] **Step 0: Poner a salvo las sondas de s107**

Viven en el scratchpad de aquella sesión, que es temporal y se limpia. La tarea 10 las necesita.

```bash
mkdir -p poc/tools
cp "C:/Users/mykl/AppData/Local/Temp/claude/C--Users-mykl-OneDrive-Scriptorium-DOCS-CODING-GIT-plugin-spectra-v0/21028acc-39b7-40b8-8908-be1ead23c3b4/scratchpad/probe_loop_seam_audible.py" poc/tools/
cp "C:/Users/mykl/AppData/Local/Temp/claude/C--Users-mykl-OneDrive-Scriptorium-DOCS-CODING-GIT-plugin-spectra-v0/21028acc-39b7-40b8-8908-be1ead23c3b4/scratchpad/probe_cue_tail_pcm.py" poc/tools/
```

Si esas rutas ya no existen, la sonda de la costura se reconstruye desde cero en la tarea 10: es
`obs_audio_loopback.py` (ya en el repo) más el disparo de la fuente, y el PoC no necesita conducir
ninguna cue.

- [ ] **Step 1: Traer las fuentes de la etiqueta 32.1.1**

```bash
cd "poc/.deps"
curl -L -o obs-32.1.1.zip https://github.com/obsproject/obs-studio/archive/refs/tags/32.1.1.zip
unzip -q obs-32.1.1.zip
```

Si el zip no trae los submódulos, `shared/media-playback` puede venir vacío. En ese caso, clonar con submódulos:

```bash
git clone --depth 1 --branch 32.1.1 --recurse-submodules https://github.com/obsproject/obs-studio.git obs-studio-32.1.1
```

- [ ] **Step 2: Comparar los cuatro archivos que sostienen la tabla**

```bash
cd "poc/.deps"
for f in shared/media-playback/media-playback/media.c libobs/obs-audio.c libobs/obs-source.c plugins/obs-ffmpeg/obs-ffmpeg-source.c; do
  echo "=== $f ==="
  diff -u "obs-studio-31.1.1/$f" "obs-studio-32.1.1/$f" | head -60
done
```

- [ ] **Step 3: Comprobar fila por fila que lo afirmado sigue en pie**

Las siete afirmaciones a verificar en el 32.1.1, cada una con lo que hay que ver:

1. En `mp_media_thread`, la rama `if (seek)` aparece **antes** de `if (pause) continue;`.
2. `mp_media_prepare_frames` calcula `actively_seeking = m->seek_next_ts && m->pause`.
3. `mp_media_play_pause` pone `m->reset_ts = !pause`, y `reset_ts()` asigna `m->play_sys_ts = os_gettime_ns()`.
4. `add_audio_buffering` existe en `obs-audio.c` y el tope por defecto es 45 ticks (`obs.c`).
5. En `source_output_audio_data`, `uint64_diff(in.timestamp, os_time) < MAX_TS_VAR` fija `using_direct_ts = true`.
6. No hay ninguna asignación de `total_buffering_ticks` a 0 en todo `libobs/`.
7. `add_audio_buffering` empieza con `if (audio_buffering_maxed(audio)) return;`.

Para la 6, que es negativa y por tanto la más fácil de afirmar mal:

```bash
grep -rn "total_buffering_ticks" poc/.deps/obs-studio-32.1.1/libobs/
```

Expected: ninguna línea que asigne 0.

- [ ] **Step 4: Escribir el veredicto**

Crear `poc/tools/a0_verify.md` con una tabla de siete filas: número de afirmación, verde o rojo, y en caso de rojo el archivo, la línea y qué cambió.

**Si alguna sale roja: parar aquí y llevarlo a revisión.** El spec dice que un A0 rojo puede reabrir los caminos 1 y 4 de s107, y eso es una decisión de diseño, no de ejecución.

- [ ] **Step 5: Commit**

`poc/` está ignorado, así que no hay nada que commitear en esta tarea. El resultado se traslada a `docs/archive/poc-resultados.md` en la tarea 11.

---

### Task 2: Generador de material con marca de posición

El tono constante de s107 mide cada cuánto se repite, no qué parte del archivo suena. Este material lleva marca para que la grabación diga dónde entra cada vuelta.

**Files:**
- Create: `poc/tools/make_material.py`
- Test: `poc/tools/test_make_material.py`

**Interfaces:**
- Produces: `make_material(path, sample_rate, fmt)` escribe el archivo. Constantes del módulo: `BODY_HZ = 480`, `HEAD_HZ = 600`, `TAIL_HZ = 400`, `MARK_MS = 100`, `LOOP_START_MS = 1000`, `LOOP_END_MS = 3000`, `DURATION_MS = 5000`.
- Produces: `expected_layout(sample_rate) -> list[tuple[int, int, int]]` devuelve tramos `(inicio_muestra, fin_muestra, hz)`.

**Diseño del material.** 5000 ms en total. La región va de 1000 a 3000 ms, por dentro, para que las rampas de los extremos del archivo no caigan nunca en una costura. Dentro de la región: 100 ms de cabecera a 600 Hz, cuerpo a 480 Hz, 100 ms de cola a 400 Hz. Fuera de la región, cuerpo a 480 Hz.

Las tres frecuencias son de ciclo entero a las dos tasas: a 44100 Hz, 600 Hz son 73,5 muestras por ciclo — **no entero**. Usar frecuencias que dividan a las dos tasas: 44100 = 2²·3²·5²·7², 48000 = 2⁷·3·5³. Divisores comunes útiles en banda audible: 300 Hz (147 y 160 muestras), 400 Hz (110,25 — no), 500 Hz (88,2 — no). El único camino limpio es **elegir por tasa**: para 48000, 480/600/400 Hz dan 100/80/120 muestras exactas; para 44100, usar 490/630/420 Hz, que dan 90/70/105 muestras exactas. El generador elige el trío según `sample_rate`.

- [ ] **Step 1: Escribir el test que falla**

```python
# poc/tools/test_make_material.py
import wave, math, os, tempfile
from make_material import make_material, expected_layout, tone_set

def test_tones_are_whole_cycle_at_both_rates():
    for rate in (44100, 48000):
        for hz in tone_set(rate).values():
            assert rate % hz == 0, f"{hz} Hz no es ciclo entero a {rate}"

def test_layout_marks_are_inside_the_region():
    for rate in (44100, 48000):
        segs = expected_layout(rate)
        head = [s for s in segs if s[2] == tone_set(rate)["head"]]
        assert len(head) == 1
        start, end, _ = head[0]
        assert start == rate * 1000 // 1000
        assert end == start + rate * 100 // 1000

def test_written_wav_has_the_expected_zero_crossings_at_segment_borders():
    for rate in (44100, 48000):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "m.wav")
            make_material(p, rate, "wav")
            w = wave.open(p)
            assert w.getframerate() == rate
            assert w.getnframes() == rate * 5000 // 1000
            import array
            a = array.array("h"); a.frombytes(w.readframes(w.getnframes()))
            for start, _, _ in expected_layout(rate):
                assert abs(a[start]) < 64, f"frontera en {start} no cruza por cero"
```

- [ ] **Step 2: Correr el test para verificar que falla**

Run: `cd poc/tools && python -m pytest test_make_material.py -v`
Expected: FAIL con `ModuleNotFoundError: No module named 'make_material'`

- [ ] **Step 3: Escribir el generador**

```python
# poc/tools/make_material.py
"""Material for the loop-seam PoC: a tone with position marks inside the region.

Every tone is a whole number of samples per cycle at its own rate, so a region
in whole milliseconds is a whole number of cycles and any transient at the seam
comes from the mechanism and not from the material.
"""
import array, math, subprocess, wave

MARK_MS = 100
LOOP_START_MS, LOOP_END_MS = 1000, 3000
DURATION_MS = 5000

def tone_set(rate):
    if rate == 48000:
        return {"body": 480, "head": 600, "tail": 400}
    if rate == 44100:
        return {"body": 490, "head": 630, "tail": 420}
    raise ValueError(f"unsupported rate {rate}")

def expected_layout(rate):
    t = tone_set(rate)
    ms = lambda v: rate * v // 1000
    return [
        (0, ms(LOOP_START_MS), t["body"]),
        (ms(LOOP_START_MS), ms(LOOP_START_MS + MARK_MS), t["head"]),
        (ms(LOOP_START_MS + MARK_MS), ms(LOOP_END_MS - MARK_MS), t["body"]),
        (ms(LOOP_END_MS - MARK_MS), ms(LOOP_END_MS), t["tail"]),
        (ms(LOOP_END_MS), ms(DURATION_MS), t["body"]),
    ]

def make_material(path, rate, fmt):
    a = array.array("h")
    for start, end, hz in expected_layout(rate):
        period = rate // hz
        for i in range(end - start):
            a.append(int(20000 * math.sin(2 * math.pi * (i % period) / period)))
    wav_path = path if fmt == "wav" else path + ".tmp.wav"
    w = wave.open(wav_path, "w")
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(a.tobytes()); w.close()
    if fmt == "mp3":
        subprocess.run(["ffmpeg", "-y", "-i", wav_path, "-b:a", "192k", path], check=True)

if __name__ == "__main__":
    make_material("material-44100.wav", 44100, "wav")
    make_material("material-48000.wav", 48000, "wav")
    make_material("material-44100.mp3", 44100, "mp3")
```

Nota sobre la fase: cada tramo arranca su seno en fase 0 (`i % period`), así que todas las fronteras de tramo cruzan por cero por construcción. Es lo que afirma el tercer test.

- [ ] **Step 4: Correr los tests**

Run: `cd poc/tools && python -m pytest test_make_material.py -v`
Expected: PASS, 3 tests.

- [ ] **Step 5: Generar los tres archivos y comprobarlos a oído**

```bash
cd poc/tools && python make_material.py
```

Expected: `material-44100.wav`, `material-48000.wav`, `material-44100.mp3`. Reproducir el wav de 48000 y confirmar que se oyen los dos cambios de tono a 1,0 s y a 2,9 s.

---

### Task 3: Referencia de concatenación esperada

Lo que el bucle **debería** entregar, calculado desde el archivo original, independiente del PoC. Es el patrón contra el que se compara la derivación.

**Files:**
- Create: `poc/tools/expected_loop.py`
- Test: `poc/tools/test_expected_loop.py`

**Interfaces:**
- Consumes: nada del PoC; solo el wav de la tarea 2.
- Produces: `expected_concat(path, loop_start_ms, loop_end_ms, loops) -> array('h')` y `entry_offsets(loop_start_ms, loop_end_ms, loops, rate) -> list[int]`, la muestra de salida en la que empieza cada vuelta.

- [ ] **Step 1: Escribir el test que falla**

```python
# poc/tools/test_expected_loop.py
import os, tempfile, array, wave
from make_material import make_material
from expected_loop import expected_concat, entry_offsets

def test_length_is_lead_in_plus_n_regions():
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "m.wav"); make_material(p, 48000, "wav")
        out = expected_concat(p, 1000, 3000, 3)
        assert len(out) == 48000 * 1 + 48000 * 2 * 3

def test_each_loop_starts_with_the_head_mark():
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "m.wav"); make_material(p, 48000, "wav")
        out = expected_concat(p, 1000, 3000, 3)
        for off in entry_offsets(1000, 3000, 3, 48000):
            assert abs(out[off]) < 64, f"la vuelta en {off} no arranca en cruce por cero"

def test_the_seam_joins_the_last_region_sample_to_the_first():
    # The invariant that matters: the sample before a seam is the last sample of
    # the region and the one after it is the first. Asserting that both are near
    # zero would only restate that the tones cross zero at segment borders, and
    # would pass on a concatenation that joined the wrong places.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "m.wav"); make_material(p, 48000, "wav")
        w = wave.open(p); src = array.array("h"); src.frombytes(w.readframes(w.getnframes()))
        out = expected_concat(p, 1000, 3000, 2)
        off = entry_offsets(1000, 3000, 2, 48000)[1]
        assert out[off - 1] == src[144000 - 1]   # last sample of the region
        assert out[off] == src[48000]            # first sample of the region
```

- [ ] **Step 2: Correr para verificar que falla**

Run: `cd poc/tools && python -m pytest test_expected_loop.py -v`
Expected: FAIL con `ModuleNotFoundError: No module named 'expected_loop'`

- [ ] **Step 3: Escribir la referencia**

```python
# poc/tools/expected_loop.py
"""The sample sequence a correct region loop must produce, computed from the
source file alone. Independent of the PoC, so a disagreement accuses the PoC."""
import array, wave

def _read(path):
    w = wave.open(path)
    a = array.array("h"); a.frombytes(w.readframes(w.getnframes()))
    return a, w.getframerate()

def entry_offsets(loop_start_ms, loop_end_ms, loops, rate):
    lead = rate * loop_start_ms // 1000
    span = rate * (loop_end_ms - loop_start_ms) // 1000
    return [lead + span * n for n in range(loops)]

def expected_concat(path, loop_start_ms, loop_end_ms, loops):
    a, rate = _read(path)
    ls = rate * loop_start_ms // 1000
    le = rate * loop_end_ms // 1000
    out = array.array("h", a[:ls])
    for _ in range(loops):
        out.extend(a[ls:le])
    return out
```

- [ ] **Step 4: Correr los tests**

Run: `cd poc/tools && python -m pytest test_expected_loop.py -v`
Expected: PASS, 3 tests.

- [ ] **Step 5: Commit**

Nada que commitear: `poc/` está ignorado. Seguir a la tarea 4.

---

### Task 4: Comparador de derivación (A3a, A5)

Compara el wav que el PoC deriva contra la concatenación esperada, muestra a muestra. Es el único instrumento con resolución de muestra, y por tanto el único que puede afirmar A3a.

**Files:**
- Create: `poc/tools/compare_derived.py`
- Test: `poc/tools/test_compare_derived.py`

**Interfaces:**
- Consumes: `expected_concat` y `entry_offsets` de la tarea 3.
- Produces: `compare(derived_path, source_path, loop_start_ms, loop_end_ms, loops) -> Report`, con `Report.exact: bool`, `Report.per_loop_offset: list[int]` (desplazamiento en muestras del punto de entrada de cada vuelta; 0 = exacto) y `Report.first_mismatch: int | None`.

- [ ] **Step 1: Escribir el test que falla**

El test construye derivaciones sintéticas: una exacta, una desplazada 48 muestras (1 ms, el techo de la vía actual) y una con un bloque perdido. Los tres casos son los que H8 y H10 destaparon.

```python
# poc/tools/test_compare_derived.py
import os, tempfile, wave, array
from make_material import make_material
from expected_loop import expected_concat
from compare_derived import compare

def _write(path, samples, rate=48000):
    w = wave.open(path, "w")
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(samples.tobytes()); w.close()

def test_exact_derivation_reports_exact():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav"); make_material(src, 48000, "wav")
        der = os.path.join(d, "d.wav")
        _write(der, expected_concat(src, 1000, 3000, 3))
        r = compare(der, src, 1000, 3000, 3)
        assert r.exact
        assert r.per_loop_offset == [0, 0, 0]

def test_a_shifted_entry_is_reported_per_loop():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav"); make_material(src, 48000, "wav")
        good = expected_concat(src, 1000, 3000, 3)
        shifted = array.array("h", good[:48000]) 
        w = wave.open(src); a = array.array("h"); a.frombytes(w.readframes(w.getnframes()))
        for _ in range(3):
            shifted.extend(a[48000 + 48:144000 + 48])
        der = os.path.join(d, "d.wav"); _write(der, shifted)
        r = compare(der, src, 1000, 3000, 3)
        assert not r.exact
        assert r.per_loop_offset == [48, 48, 48]

def test_a_longer_derivation_still_reports_exact_over_the_prefix():
    # A real take runs for as long as OBS is open, so the derivation always has
    # more loops than the ones being judged.
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav"); make_material(src, 48000, "wav")
        der = os.path.join(d, "d.wav")
        _write(der, expected_concat(src, 1000, 3000, 7))
        r = compare(der, src, 1000, 3000, 3)
        assert r.exact
        assert r.short_by == 0

def test_a_derivation_that_stopped_early_is_reported_short_not_wrong():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav"); make_material(src, 48000, "wav")
        der = os.path.join(d, "d.wav")
        _write(der, expected_concat(src, 1000, 3000, 2))
        r = compare(der, src, 1000, 3000, 5)
        assert not r.exact
        assert r.short_by == 48000 * 2 * 3

def test_a_dropped_block_is_caught_even_though_entries_look_right():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav"); make_material(src, 48000, "wav")
        good = expected_concat(src, 1000, 3000, 3)
        dropped = array.array("h", good[:60000]) + array.array("h", good[61024:])
        der = os.path.join(d, "d.wav"); _write(der, dropped)
        r = compare(der, src, 1000, 3000, 3)
        assert not r.exact
        assert r.first_mismatch == 60000
```

- [ ] **Step 2: Correr para verificar que falla**

Run: `cd poc/tools && python -m pytest test_compare_derived.py -v`
Expected: FAIL con `ModuleNotFoundError: No module named 'compare_derived'`

- [ ] **Step 3: Escribir el comparador**

```python
# poc/tools/compare_derived.py
"""Sample-exact comparison of what the PoC handed over against what a correct
region loop must produce. The only instrument in this bench with sample
resolution: the loopback recording crosses a mixer, monitoring, a device and a
lossy encoder, and cannot resolve one sample."""
import array, wave
from dataclasses import dataclass, field
from expected_loop import expected_concat, entry_offsets

@dataclass
class Report:
    exact: bool
    per_loop_offset: list = field(default_factory=list)
    first_mismatch: int = None
    short_by: int = 0   # derivation did not reach the requested number of loops

def _read(path):
    w = wave.open(path)
    a = array.array("h"); a.frombytes(w.readframes(w.getnframes()))
    return a, w.getframerate()

def _find_offset(derived, expected, at, window):
    # Search the shift that best matches a short stretch of the expected entry.
    probe = expected[at:at + 512]
    best, best_err = 0, None
    for shift in range(-window, window + 1):
        i = at + shift
        if i < 0 or i + 512 > len(derived):
            continue
        err = sum(abs(derived[i + k] - probe[k]) for k in range(0, 512, 8))
        if best_err is None or err < best_err:
            best, best_err = shift, err
    return best

def compare(derived_path, source_path, loop_start_ms, loop_end_ms, loops):
    """Judges the first `loops` turns of the derivation.

    The derivation keeps growing for as long as OBS is open, so requiring equal
    lengths would fail every real take. What is required is that the derivation
    reaches the expected length and agrees with it over that prefix.
    """
    derived, rate = _read(derived_path)
    expected = expected_concat(source_path, loop_start_ms, loop_end_ms, loops)
    offsets = entry_offsets(loop_start_ms, loop_end_ms, loops, rate)
    if len(derived) < len(expected):
        return Report(exact=False, per_loop_offset=[], first_mismatch=None,
                      short_by=len(expected) - len(derived))
    first = None
    for i in range(len(expected)):
        if derived[i] != expected[i]:
            first = i
            break
    if first is None:
        return Report(exact=True, per_loop_offset=[0] * loops)
    per_loop = [_find_offset(derived, expected, at, rate // 100) for at in offsets]
    return Report(exact=False, per_loop_offset=per_loop, first_mismatch=first)
```

- [ ] **Step 4: Correr los tests**

Run: `cd poc/tools && python -m pytest test_compare_derived.py -v`
Expected: PASS, 3 tests.

---

### Task 5: Localizador de marcas en la grabación (A2, A3b)

Sobre la grabación por loopback. No puede resolver una muestra, y no lo intenta: localiza las marcas para decir dónde está cada costura, y ese dato es el que convierte A2 de "cero transitorios" (imposible, hay suelo) en "cero transitorios **en las costuras**".

**Files:**
- Create: `poc/tools/locate_marks.py`
- Test: `poc/tools/test_locate_marks.py`

**Interfaces:**
- Consumes: `tone_set` de la tarea 2.
- Produces: `locate(recording_path, rate_of_material) -> Marks`, con `Marks.entries: list[float]` (segundos de cada entrada detectada), `Marks.seams: list[float]` (segundos de cada costura) e `Marks.interval_ms: list[float]`.

- [ ] **Step 1: Escribir el test que falla**

```python
# poc/tools/test_locate_marks.py
import os, tempfile, wave, array
from make_material import make_material
from expected_loop import expected_concat
from locate_marks import locate

def _write(path, samples, rate=48000):
    w = wave.open(path, "w")
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(samples.tobytes()); w.close()

def test_entries_are_found_at_the_expected_seconds():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav"); make_material(src, 48000, "wav")
        rec = os.path.join(d, "r.wav"); _write(rec, expected_concat(src, 1000, 3000, 4))
        m = locate(rec, 48000)
        assert len(m.entries) == 4
        for got, want in zip(m.entries, [1.0, 3.0, 5.0, 7.0]):
            assert abs(got - want) < 0.01

def test_interval_is_the_region_length_and_does_not_drift():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav"); make_material(src, 48000, "wav")
        rec = os.path.join(d, "r.wav"); _write(rec, expected_concat(src, 1000, 3000, 5))
        m = locate(rec, 48000)
        for iv in m.interval_ms:
            assert abs(iv - 2000.0) < 10.0
```

- [ ] **Step 2: Correr para verificar que falla**

Run: `cd poc/tools && python -m pytest test_locate_marks.py -v`
Expected: FAIL con `ModuleNotFoundError: No module named 'locate_marks'`

- [ ] **Step 3: Escribir el localizador**

Detecta la cabecera (600 Hz a 48000, 630 a 44100) por energía en su banda, con ventanas de 10 ms y correlación contra un seno de esa frecuencia. La costura es el final de la cola: `entrada_siguiente` menos un salto de ventana.

```python
# poc/tools/locate_marks.py
"""Where each loop enters, read off the recording. Resolution is that of the
capture chain (mixer, monitoring, device, lossy encoder): milliseconds, not
samples. Sample-level claims belong to compare_derived."""
import array, math, wave
from dataclasses import dataclass, field
from make_material import tone_set, MARK_MS

WIN_MS = 10

@dataclass
class Marks:
    entries: list = field(default_factory=list)
    seams: list = field(default_factory=list)
    interval_ms: list = field(default_factory=list)

def _goertzel(samples, rate, hz):
    k = int(0.5 + len(samples) * hz / rate)
    w = 2 * math.pi * k / len(samples)
    c = 2 * math.cos(w)
    s1 = s2 = 0.0
    for x in samples:
        s0 = x + c * s1 - s2
        s2, s1 = s1, s0
    return s1 * s1 + s2 * s2 - c * s1 * s2

def locate(recording_path, material_rate):
    w = wave.open(recording_path)
    rate = w.getframerate()
    ch = w.getnchannels()
    a = array.array("h"); a.frombytes(w.readframes(w.getnframes()))
    if ch > 1:
        a = array.array("h", a[::ch])
    head_hz = tone_set(material_rate)["head"]
    body_hz = tone_set(material_rate)["body"]
    win = rate * WIN_MS // 1000
    flags = []
    for i in range(0, len(a) - win, win):
        seg = a[i:i + win]
        flags.append(_goertzel(seg, rate, head_hz) > 4.0 * _goertzel(seg, rate, body_hz))
    entries = []
    for i, f in enumerate(flags):
        if f and (i == 0 or not flags[i - 1]):
            entries.append(i * win / rate)
    seams = entries[1:]
    intervals = [(b - a_) * 1000.0 for a_, b in zip(entries, entries[1:])]
    return Marks(entries=entries, seams=seams, interval_ms=intervals)
```

- [ ] **Step 4: Correr los tests**

Run: `cd poc/tools && python -m pytest test_locate_marks.py -v`
Expected: PASS, 2 tests.

---

### Task 6: El lector de bucle en C++, por índice de muestra

La pieza que carga la afirmación central: la costura ocurre **dentro** de un bloque, nunca entre dos. Es lógica pura, sin OBS y sin FFmpeg, así que se prueba sola.

**Files:**
- Create: `poc/src/loop_reader.h`
- Create: `poc/tests/test_loop_reader.cpp`
- Modify: `poc/CMakeLists.txt` (añadir el target de test)

**Interfaces:**
- Produces: `struct LoopReader { LoopReader(const float* data, size_t frames, size_t loop_start, size_t loop_end); size_t fill(float* out, size_t n); size_t loops_done() const; size_t cursor() const; };` — `fill` escribe exactamente `n` muestras y devuelve cuántas costuras cruzó al hacerlo.

- [ ] **Step 1: Escribir el test que falla**

```cpp
// poc/tests/test_loop_reader.cpp
#include "../src/loop_reader.h"
#include <cassert>
#include <cstdio>
#include <vector>

static std::vector<float> ramp(size_t n) {
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = static_cast<float>(i);
    return v;
}

static void seam_falls_inside_a_block() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 300);
    std::vector<float> out(250);
    r.fill(out.data(), out.size());          // 0..249, no seam yet
    std::vector<float> out2(100);
    size_t seams = r.fill(out2.data(), out2.size());   // 250..299 then 100..149
    assert(seams == 1);
    assert(out2[49] == 299.0f);
    assert(out2[50] == 100.0f);              // the seam is inside this block
    printf("ok seam_falls_inside_a_block\n");
}

static void every_block_is_completely_filled() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 110);   // 10-sample region
    std::vector<float> out(1024, -1.0f);
    r.fill(out.data(), out.size());
    for (size_t i = 0; i < out.size(); ++i) assert(out[i] >= 0.0f);
    printf("ok every_block_is_completely_filled\n");
}

static void a_region_shorter_than_a_block_wraps_many_times() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 110);
    std::vector<float> out(1024);
    r.fill(out.data(), out.size());           // consumes lead-in then wraps
    assert(r.loops_done() >= 90);
    printf("ok a_region_shorter_than_a_block_wraps_many_times\n");
}

static void the_lead_in_before_the_region_plays_once() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 300);
    std::vector<float> out(150);
    r.fill(out.data(), out.size());
    assert(out[0] == 0.0f);
    assert(out[99] == 99.0f);
    assert(out[100] == 100.0f);
    assert(r.loops_done() == 0);
    printf("ok the_lead_in_before_the_region_plays_once\n");
}

int main() {
    seam_falls_inside_a_block();
    every_block_is_completely_filled();
    a_region_shorter_than_a_block_wraps_many_times();
    the_lead_in_before_the_region_plays_once();
    printf("all loop_reader tests passed\n");
    return 0;
}
```

- [ ] **Step 2: Añadir el target de test al CMake del PoC**

En `poc/CMakeLists.txt`, después de la línea `set_target_properties_plugin(...)`, añadir:

```cmake
# Standalone test for the sample-domain logic. No libobs, no FFmpeg: this is the
# part that carries the sample-accuracy claim, so it has to be runnable alone.
add_executable(poc-tests tests/test_loop_reader.cpp)
target_include_directories(poc-tests PRIVATE src)
set_target_properties(poc-tests PROPERTIES CXX_STANDARD 17)
```

- [ ] **Step 3: Correr para verificar que falla**

```bash
cmake --build poc/build_x64 --config RelWithDebInfo --target poc-tests
```

Expected: FAIL al compilar, `cannot open source file "../src/loop_reader.h"`.

- [ ] **Step 4: Escribir el lector**

```cpp
// poc/src/loop_reader.h
#pragma once
#include <cstddef>

// Region loop by sample index. A block is always filled completely: when the
// cursor reaches loop_end it continues from loop_start inside the same block,
// so the seam never falls between two blocks and there is no gap to cover and
// no jump to wait for. That property is the whole point of the bench.
class LoopReader {
public:
    LoopReader(const float* data, std::size_t frames, std::size_t loop_start, std::size_t loop_end)
        : data_(data), frames_(frames), start_(loop_start), end_(loop_end) {}

    // Writes exactly n samples. Returns how many seams were crossed.
    std::size_t fill(float* out, std::size_t n) {
        std::size_t seams = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (cursor_ >= end_ && end_ > start_) {
                cursor_ = start_;
                ++loops_done_;
                ++seams;
            }
            out[i] = cursor_ < frames_ ? data_[cursor_] : 0.0f;
            ++cursor_;
        }
        return seams;
    }

    std::size_t loops_done() const { return loops_done_; }
    std::size_t cursor() const { return cursor_; }

private:
    const float* data_;
    std::size_t frames_;
    std::size_t start_;
    std::size_t end_;
    std::size_t cursor_{0};
    std::size_t loops_done_{0};
};
```

- [ ] **Step 5: Correr los tests**

```bash
cmake --build poc/build_x64 --config RelWithDebInfo --target poc-tests
./poc/build_x64/RelWithDebInfo/poc-tests.exe
```

Expected: cuatro líneas `ok ...` y `all loop_reader tests passed`, salida 0.

---

### Task 7: Decodificador a RAM y remuestreo después de concatenar

El orden importa y es una decisión del spec: los ejemplos son 44100 y OBS mezcla a 48000. Remuestrear antes de concatenar dejaría los puntos de bucle en muestras fraccionarias de salida. Se concatena en el dominio del archivo y se remuestrea después, sin reiniciar el remuestreador en la costura.

**Files:**
- Create: `poc/src/decode_to_ram.h`
- Create: `poc/src/decode_to_ram.cpp`
- Modify: `poc/CMakeLists.txt` (enlazar FFmpeg)

**Interfaces:**
- Consumes: nada de tareas anteriores.
- Produces: `struct DecodedFile { std::vector<float> samples; int rate; int channels; };` y `bool decode_to_ram(const char* path, DecodedFile& out);` — mono o el primer canal, float, a la tasa **del archivo** (sin remuestrear).
- Produces: `struct Resampler { Resampler(int in_rate, int out_rate, int channels); std::size_t process(const float* in, std::size_t in_frames, float* out, std::size_t out_cap); };` — estado persistente entre llamadas, nunca se reinicia.

- [ ] **Step 1: Enlazar FFmpeg en el CMake del PoC**

Mismo patrón que usa el plugin del producto en `host/CMakeLists.txt:212-217`, que se lee como referencia y **no se modifica**. En `poc/CMakeLists.txt`, antes de `set_target_properties_plugin`:

```cmake
# FFmpeg from the prebuilt obs-deps already on CMAKE_PREFIX_PATH. OBS loads the
# same DLLs in-process, so nothing new ships.
find_path(FFMPEG_INCLUDE_DIR libavformat/avformat.h REQUIRED)
find_library(AVFORMAT_LIBRARY avformat REQUIRED)
find_library(AVCODEC_LIBRARY avcodec REQUIRED)
find_library(AVUTIL_LIBRARY avutil REQUIRED)
find_library(SWRESAMPLE_LIBRARY swresample REQUIRED)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${FFMPEG_INCLUDE_DIR})
target_link_libraries(
  ${CMAKE_PROJECT_NAME}
  PRIVATE ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY} winmm
)
```

Y añadir el fuente nuevo a la lista existente:

```cmake
target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.cpp src/browser-panel.hpp src/decode_to_ram.cpp)
```

- [ ] **Step 2: Reconfigurar y comprobar que FFmpeg se encuentra**

```bash
cmake -S poc -B poc/build_x64
```

Expected: configura sin errores. Si alguna `find_library` falla, la ruta de obs-deps no está en `CMAKE_PREFIX_PATH`; el valor correcto está en `poc/build_x64/CMakeCache.txt`.

- [ ] **Step 3: Escribir el decodificador y el remuestreador**

```cpp
// poc/src/decode_to_ram.h
#pragma once
#include <cstddef>
#include <vector>

struct DecodedFile {
    std::vector<float> samples;   // first channel only, file rate, no resampling
    int rate{0};
    int channels{0};
};

// Whole file into memory. Deliberate: streaming from disk is a product concern
// and would put I/O inside the clock measurement.
bool decode_to_ram(const char* path, DecodedFile& out);

// Rate conversion applied AFTER the loop concatenation, never reset at a seam:
// its filter crosses the seam with continuous state. Resampling before
// concatenating would put the loop points on fractional output samples.
struct Resampler {
    Resampler(int in_rate, int out_rate, int channels);
    ~Resampler();
    Resampler(const Resampler&) = delete;
    Resampler& operator=(const Resampler&) = delete;
    std::size_t process(const float* in, std::size_t in_frames, float* out, std::size_t out_cap);
    bool passthrough() const { return swr_ == nullptr; }
private:
    struct SwrContext* swr_{nullptr};
    int channels_{1};
};
```

```cpp
// poc/src/decode_to_ram.cpp
#include "decode_to_ram.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

bool decode_to_ram(const char* path, DecodedFile& out) {
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path, nullptr, nullptr) != 0) return false;
    if (avformat_find_stream_info(fmt, nullptr) < 0) { avformat_close_input(&fmt); return false; }
    int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (idx < 0) { avformat_close_input(&fmt); return false; }
    AVStream* st = fmt->streams[idx];
    const AVCodec* dec = avcodec_find_decoder(st->codecpar->codec_id);
    AVCodecContext* ctx = avcodec_alloc_context3(dec);
    avcodec_parameters_to_context(ctx, st->codecpar);
    if (avcodec_open2(ctx, dec, nullptr) < 0) {
        avcodec_free_context(&ctx); avformat_close_input(&fmt); return false;
    }
    out.rate = ctx->sample_rate;
    out.channels = ctx->ch_layout.nb_channels;
    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    while (av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == idx && avcodec_send_packet(ctx, pkt) == 0) {
            while (avcodec_receive_frame(ctx, frame) == 0) {
                for (int i = 0; i < frame->nb_samples; ++i) {
                    float v = 0.0f;
                    switch (ctx->sample_fmt) {
                    case AV_SAMPLE_FMT_FLTP: v = reinterpret_cast<float*>(frame->data[0])[i]; break;
                    case AV_SAMPLE_FMT_FLT:  v = reinterpret_cast<float*>(frame->data[0])[i * out.channels]; break;
                    case AV_SAMPLE_FMT_S16P: v = reinterpret_cast<int16_t*>(frame->data[0])[i] / 32768.0f; break;
                    case AV_SAMPLE_FMT_S16:  v = reinterpret_cast<int16_t*>(frame->data[0])[i * out.channels] / 32768.0f; break;
                    default: break;
                    }
                    out.samples.push_back(v);
                }
            }
        }
        av_packet_unref(pkt);
    }
    av_frame_free(&frame);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    return !out.samples.empty();
}

Resampler::Resampler(int in_rate, int out_rate, int channels) : channels_(channels) {
    if (in_rate == out_rate) return;   // passthrough: no filter, no state
    AVChannelLayout layout;
    av_channel_layout_default(&layout, channels);
    swr_alloc_set_opts2(&swr_, &layout, AV_SAMPLE_FMT_FLTP, out_rate,
                        &layout, AV_SAMPLE_FMT_FLTP, in_rate, 0, nullptr);
    swr_init(swr_);
}

Resampler::~Resampler() { if (swr_) swr_free(&swr_); }

std::size_t Resampler::process(const float* in, std::size_t in_frames, float* out, std::size_t out_cap) {
    if (!swr_) {
        std::size_t n = in_frames < out_cap ? in_frames : out_cap;
        for (std::size_t i = 0; i < n; ++i) out[i] = in[i];
        return n;
    }
    const uint8_t* in_planes[1] = {reinterpret_cast<const uint8_t*>(in)};
    uint8_t* out_planes[1] = {reinterpret_cast<uint8_t*>(out)};
    int n = swr_convert(swr_, out_planes, static_cast<int>(out_cap),
                        in_planes, static_cast<int>(in_frames));
    return n < 0 ? 0 : static_cast<std::size_t>(n);
}
```

- [ ] **Step 4: Compilar**

```bash
cmake --build poc/build_x64 --config RelWithDebInfo
```

Expected: compila sin errores ni avisos nuevos.

- [ ] **Step 5: Comprobar el decodificador contra la referencia de Python**

El PoC expone temporalmente, en `obs_module_load`, una decodificación del material de 48000 que escribe las muestras a `%TEMP%\poc-decoded.wav`. Comparar con el original:

```bash
python -c "
import wave, array
a = wave.open(r'poc/tools/material-48000.wav'); b = wave.open(r'$env:TEMP\poc-decoded.wav')
x = array.array('h'); x.frombytes(a.readframes(a.getnframes()))
y = array.array('h'); y.frombytes(b.readframes(b.getnframes()))
print('frames', len(x), len(y))
print('max diff', max(abs(p-q) for p,q in zip(x,y)))
"
```

Expected: mismo número de frames y diferencia máxima de 1 (redondeo de float a int16). Una diferencia mayor significa que la rama de `sample_fmt` elegida es la equivocada.

---

### Task 8: Reloj, fuente de OBS y derivación (configuración S1)

Aquí se junta todo y aparece el supuesto central: A1. La derivación se escribe **antes** de entregar, porque es lo único que permite separar "lo hacemos mal" de "OBS lo estropea".

**Files:**
- Create: `poc/src/poc_audio_source.h`
- Create: `poc/src/poc_audio_source.cpp`
- Modify: `poc/src/plugin-main.cpp` (registrar la fuente y arrancarla)
- Modify: `poc/CMakeLists.txt` (añadir el fuente)

**Interfaces:**
- Consumes: `LoopReader` (tarea 6), `decode_to_ram` y `Resampler` (tarea 7).
- Produces: tipo de fuente OBS `spectra_poc_audio`. Variables de entorno: `SPECTRA_POC_FILE` (ruta del material), `SPECTRA_POC_DERIVE` (ruta del wav de derivación; sin ella no se deriva), `SPECTRA_POC_TRACE` (ruta de la traza; sin ella no se traza).

- [ ] **Step 1: Escribir la fuente y su hilo de reloj**

```cpp
// poc/src/poc_audio_source.h
#pragma once
void poc_audio_register();
```

```cpp
// poc/src/poc_audio_source.cpp
#include "poc_audio_source.h"
#include "decode_to_ram.h"
#include "loop_reader.h"

#include <obs-module.h>
#include <util/platform.h>
#include <util/threading.h>

#include <windows.h>
#include <timeapi.h>   // timeBeginPeriod; link winmm

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr std::size_t kBlock = 1024;   // AUDIO_OUTPUT_FRAMES
constexpr int kLoopStartMs = 1000;
constexpr int kLoopEndMs = 3000;

struct PocSource {
    obs_source_t* source{nullptr};
    DecodedFile file;
    std::vector<float> block;
    std::unique_ptr<LoopReader> reader;
    std::unique_ptr<Resampler> resampler;
    std::thread thread;
    std::atomic<bool> run{false};
    std::FILE* derive{nullptr};
    std::FILE* trace{nullptr};
    std::uint64_t anchor{0};
    std::uint64_t blocks{0};
    int out_rate{48000};
};

// Minimal 16-bit mono wav header, patched on close with the real length.
void write_wav_header(std::FILE* f, int rate) {
    const char* riff = "RIFF----WAVEfmt ";
    std::fwrite(riff, 1, 16, f);
    std::uint32_t sz = 16; std::uint16_t fmt = 1, ch = 1, bits = 16;
    std::uint32_t byte_rate = rate * 2; std::uint16_t align = 2;
    std::fwrite(&sz, 4, 1, f); std::fwrite(&fmt, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    std::fwrite(&rate, 4, 1, f); std::fwrite(&byte_rate, 4, 1, f);
    std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data----", 1, 8, f);
}

void patch_wav_sizes(std::FILE* f) {
    long end = std::ftell(f);
    std::uint32_t data = static_cast<std::uint32_t>(end - 44);
    std::uint32_t riff = static_cast<std::uint32_t>(end - 8);
    std::fseek(f, 4, SEEK_SET); std::fwrite(&riff, 4, 1, f);
    std::fseek(f, 40, SEEK_SET); std::fwrite(&data, 4, 1, f);
}

void clock_thread(PocSource* s) {
    // A block at 48 kHz is 21.3 ms, and the Windows scheduler's default timer
    // granularity is ~15.6 ms: without raising it, the sleep quantises to the
    // wrong grid and A1 would fail for a reason that has nothing to do with
    // OBS. Raised for the life of the thread and dropped on exit.
    timeBeginPeriod(1);
    const std::uint64_t block_ns = kBlock * 1000000000ULL / s->out_rate;
    s->anchor = os_gettime_ns();
    // Sized for the worst case: a file rate above the mix rate needs more input
    // frames than a block. kBlock*2 would already overflow at 96 kHz.
    std::vector<float> raw(kBlock * s->file.rate / s->out_rate + kBlock);
    while (s->run.load()) {
        // The timestamp comes from a single anchor plus the block number, never
        // from accumulating how long each sleep actually took: accumulating
        // measures our own drift and blames OBS for it.
        const std::uint64_t ts = s->anchor + s->blocks * block_ns;

        // Fill in file-rate samples first, always. Concatenation happens in the
        // file domain so the loop points stay on whole file samples; the
        // resampler runs after, and its state is never reset at a seam.
        const std::size_t need = s->resampler->passthrough()
                                     ? kBlock
                                     : kBlock * s->file.rate / s->out_rate + 2;
        s->reader->fill(raw.data(), need);

        // The derivation is taken HERE, before the resampler, so it is in the
        // file's sample domain -- which is what "sample accuracy" means in this
        // bench, and the only domain where an exact comparison is possible. A
        // tap after the resampler could not be compared sample to sample with
        // the source at a different rate.
        if (s->derive) {
            for (std::size_t i = 0; i < need; ++i) {
                std::int16_t q = static_cast<std::int16_t>(raw[i] * 32767.0f);
                std::fwrite(&q, 2, 1, s->derive);
            }
        }

        if (s->resampler->passthrough()) {
            for (std::size_t i = 0; i < kBlock; ++i) s->block[i] = raw[i];
        } else {
            std::size_t got = s->resampler->process(raw.data(), need, s->block.data(), kBlock);
            for (std::size_t i = got; i < kBlock; ++i) s->block[i] = 0.0f;
        }
        // Patch the wav sizes every few seconds, not only on destroy: if OBS is
        // killed instead of closed, an unpatched header leaves the derivation
        // unreadable and the whole take is lost.
        if (s->derive && (s->blocks % 256) == 0) {
            long here = std::ftell(s->derive);
            patch_wav_sizes(s->derive);
            std::fseek(s->derive, here, SEEK_SET);
            std::fflush(s->derive);
        }
        if (s->trace) {
            std::fprintf(s->trace, "%llu %llu %lld\n",
                         static_cast<unsigned long long>(s->blocks),
                         static_cast<unsigned long long>(ts),
                         static_cast<long long>(os_gettime_ns()) - static_cast<long long>(ts));
            std::fflush(s->trace);
        }

        struct obs_source_audio out = {};
        out.data[0] = reinterpret_cast<const std::uint8_t*>(s->block.data());
        out.frames = static_cast<std::uint32_t>(kBlock);
        out.format = AUDIO_FORMAT_FLOAT_PLANAR;
        out.samples_per_sec = static_cast<std::uint32_t>(s->out_rate);
        out.speakers = SPEAKERS_MONO;
        out.timestamp = ts;
        obs_source_output_audio(s->source, &out);

        ++s->blocks;
        const std::uint64_t next = s->anchor + s->blocks * block_ns;
        const std::uint64_t now = os_gettime_ns();
        if (next > now) os_sleepto_ns(next);
    }
    timeEndPeriod(1);
}

void* create(obs_data_t*, obs_source_t* source) {
    auto* s = new PocSource();
    s->source = source;
    const char* path = getenv("SPECTRA_POC_FILE");
    if (!path || !decode_to_ram(path, s->file)) { delete s; return nullptr; }
    s->out_rate = static_cast<int>(audio_output_get_sample_rate(obs_get_audio()));
    const std::size_t ls = static_cast<std::size_t>(s->file.rate) * kLoopStartMs / 1000;
    const std::size_t le = static_cast<std::size_t>(s->file.rate) * kLoopEndMs / 1000;
    s->reader.reset(new LoopReader(s->file.samples.data(), s->file.samples.size(), ls, le));
    s->resampler.reset(new Resampler(s->file.rate, s->out_rate, 1));
    s->block.resize(kBlock);
    if (const char* d = getenv("SPECTRA_POC_DERIVE")) {
        s->derive = fopen(d, "wb");
        // File rate, not out rate: the tap is taken before the resampler.
        if (s->derive) write_wav_header(s->derive, s->file.rate);
    }
    if (const char* t = getenv("SPECTRA_POC_TRACE")) s->trace = fopen(t, "w");
    s->run.store(true);
    s->thread = std::thread(clock_thread, s);
    return s;
}

void destroy(void* data) {
    auto* s = static_cast<PocSource*>(data);
    s->run.store(false);
    if (s->thread.joinable()) s->thread.join();
    if (s->derive) { patch_wav_sizes(s->derive); fclose(s->derive); }
    if (s->trace) fclose(s->trace);
    delete s;
}

const char* get_name(void*) { return "Spectra PoC Audio"; }

}  // namespace

void poc_audio_register() {
    struct obs_source_info info = {};
    info.id = "spectra_poc_audio";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_AUDIO;
    info.get_name = get_name;
    info.create = create;
    info.destroy = destroy;
    obs_register_source(&info);
}
```

- [ ] **Step 2: Registrarla y ponerla en un canal de salida**

En `poc/src/plugin-main.cpp`, dentro de `obs_module_load`, junto al resto de registros:

```cpp
#include "poc_audio_source.h"
// ...
poc_audio_register();
```

Y en `obs_module_post_load`, crearla y ponerla en el canal 53 (libre: la primera ronda usó 62, 61, 60-58, 56, 55, 54):

```cpp
// S1: direct channel. Sounds with no scene, nothing of ours in between.
// Declared at this scope because task 9 adds an S2 branch that also uses it.
obs_source_t* poc_audio = obs_source_create("spectra_poc_audio", "spectra-poc-audio", nullptr, nullptr);
obs_source_set_hidden(poc_audio, true);
obs_set_output_source(53, poc_audio);
```

Nota para quien ejecute la tarea 9: esa tarea sustituye la última línea por un `if/else`, así que
`poc_audio` tiene que quedar declarada **antes** de la rama, no dentro de ella.

- [ ] **Step 3: Añadir el fuente al CMake y compilar**

```cmake
target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.cpp src/browser-panel.hpp src/decode_to_ram.cpp src/poc_audio_source.cpp)
```

```bash
cmake -S poc -B poc/build_x64 && cmake --build poc/build_x64 --config RelWithDebInfo
```

Expected: compila.

- [ ] **Step 4: Instalar y arrancar OBS con el entorno puesto**

```powershell
New-Item -ItemType Directory -Force "$env:ProgramData\obs-studio\plugins\spectra-poc\bin\64bit"
Copy-Item "poc\build_x64\RelWithDebInfo\spectra-poc.dll" "$env:ProgramData\obs-studio\plugins\spectra-poc\bin\64bit\" -Force
$env:SPECTRA_POC_FILE   = "<repo>\poc\tools\material-48000.wav"
$env:SPECTRA_POC_DERIVE = "$env:TEMP\poc-derived.wav"
$env:SPECTRA_POC_TRACE  = "$env:TEMP\poc-trace.txt"
& "C:\Program Files (x86)\Steam\steamapps\common\OBS Studio\bin\64bit\obs64.exe"
```

Expected: se oye el material en bucle. En el mixer aparece `spectra-poc-audio`.

- [ ] **Step 5: Comprobar A3a antes de medir nada más**

```bash
cd poc/tools && python -c "
from compare_derived import compare
r = compare(r'$env:TEMP\poc-derived.wav', 'material-48000.wav', 1000, 3000, 20)
print('exact:', r.exact)
print('per loop offset:', r.per_loop_offset)
print('first mismatch:', r.first_mismatch)
"
```

Expected para A3a en verde: `exact: True` y `per loop offset: [0]*20`.

Si sale `exact: False` con `first_mismatch` en un múltiplo de 1024, es un bloque perdido o duplicado en el hilo. Si sale con desplazamiento constante en todas las vueltas, es el cálculo de `ls`/`le`. Los dos son defectos del PoC, no de OBS: arreglar aquí antes de seguir.

---

### Task 9: Configuración S2 — la fuente como miembro de bus

S1 sola validaría una configuración que C1 no va a usar. En C1 la cue es miembro de un bus, y la cadencia del bus pasa a ser la nuestra. Esto es lo que S2 mide.

**Files:**
- Modify: `poc/src/plugin-main.cpp`

**Interfaces:**
- Consumes: la fuente `spectra_poc_audio` de la tarea 8.
- Produces: variable de entorno `SPECTRA_POC_BUS=1` para elegir S2 en vez de S1.

- [ ] **Step 1: Montar el bus mínimo en el PoC**

El PoC no puede usar `spectra_bus` (vive en el plugin del producto, que no se toca). Se replica la parte que importa: una fuente asíncrona que recibe por callback de captura y reinyecta con el timestamp del miembro, que es exactamente lo que hace `real_obs_backend.cpp:585-632`.

En `poc/src/plugin-main.cpp`:

```cpp
// S2: the member's audio is captured and re-injected by a second source, which
// is what the product's bus does. The point is that the capture callback still
// fires for a source we feed ourselves, so the bus cadence becomes ours.
#include <cstdlib>
#include <string>

static obs_source_t* g_bus = nullptr;

static void on_poc_member_audio(void*, obs_source_t*, const struct audio_data* audio, bool muted) {
    if (!g_bus || !audio->frames || muted) return;
    struct obs_source_audio out = {};
    out.data[0] = audio->data[0];
    out.frames = audio->frames;
    out.format = AUDIO_FORMAT_FLOAT_PLANAR;
    out.samples_per_sec = audio_output_get_sample_rate(obs_get_audio());
    out.speakers = SPEAKERS_MONO;
    out.timestamp = audio->timestamp;
    obs_source_output_audio(g_bus, &out);
}
```

Y en `obs_module_post_load`, sustituyendo el bloque de S1 cuando `SPECTRA_POC_BUS` esté puesta:

```cpp
if (getenv("SPECTRA_POC_BUS")) {
    obs_data_t* bus_settings = obs_data_create();
    obs_data_set_bool(bus_settings, "sink", true);
    g_bus = obs_source_create("spectra_poc_audio", "spectra-poc-bus", bus_settings, nullptr);
    obs_data_release(bus_settings);
    obs_source_set_hidden(g_bus, true);
    obs_set_output_source(53, g_bus);
    obs_source_add_active_child(g_bus, poc_audio);
    obs_source_add_audio_capture_callback(poc_audio, on_poc_member_audio, nullptr);
    obs_source_set_audio_mixers(poc_audio, 0);
    obs_source_set_monitoring_type(poc_audio, OBS_MONITORING_TYPE_NONE);
} else {
    obs_set_output_source(53, poc_audio);
}
```

El bus reusa el mismo tipo de fuente, pero sin `SPECTRA_POC_FILE` su `create` devolvería `nullptr`. Añadir en `create` de `poc_audio_source.cpp`, antes de decodificar:

```cpp
// The bus role is a sink: no file, no clock thread, it only re-injects what the
// member's capture callback hands it. Decided by settings and not by the source
// name, because whether libobs has set the name by the time create() runs is an
// assumption, and settings are passed in explicitly.
if (settings && obs_data_get_bool(settings, "sink")) {
    auto* sink = new PocSource();
    sink->source = source;
    return sink;
}
```

Eso obliga a nombrar el primer parámetro de `create`, que hasta ahora estaba sin usar:

```cpp
void* create(obs_data_t* settings, obs_source_t* source) {
```

Y a crear el bus con ese ajuste puesto:

```cpp
obs_data_t* bus_settings = obs_data_create();
obs_data_set_bool(bus_settings, "sink", true);
g_bus = obs_source_create("spectra_poc_audio", "spectra-poc-bus", bus_settings, nullptr);
obs_data_release(bus_settings);
```

- [ ] **Step 2: Compilar**

```bash
cmake --build poc/build_x64 --config RelWithDebInfo
```

Expected: compila.

- [ ] **Step 3: Correr S2 y comprobar que suena**

```powershell
$env:SPECTRA_POC_BUS = "1"
```

Cerrar OBS, recopiar el dll, relanzar. Expected: se sigue oyendo el material, y en el mixer aparecen las dos fuentes con `spectra-poc-audio` en silencio (mixers a 0) y `spectra-poc-bus` moviéndose.

- [ ] **Step 4: Comprobar que A3a sigue exacto en S2**

Misma comprobación del paso 5 de la tarea 8. Expected: `exact: True`. La derivación la escribe el miembro, así que S2 no debería cambiarla; si cambia, el bus está perdiendo bloques.

---

### Task 10: Las tomas de medida

Todo lo anterior construye el banco. Esta tarea lo usa.

**Files:**
- Create: `poc/tools/run_takes.md` (protocolo y resultados en bruto)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: las cifras de A1, A2, A3b, A4 y A5.

- [ ] **Step 1: A1 en S1 y en S2, 10 minutos cada una**

Precondición de toma válida, que el spec exige: OBS relanzado limpio y **ninguna línea `adding N milliseconds of audio buffering` en el log desde el arranque** hasta el inicio de la toma. `total_buffering_ticks` no se reinicia nunca y es interno, así que el log desde el arranque es la única forma de saber que el búfer está a cero. Una toma que arranque con búfer acumulado se descarta.

```powershell
Select-String -Path "$env:APPDATA\obs-studio\logs\*.txt" -Pattern "audio buffering|Restarting source audio" | Select-Object -Last 20
```

Criterio: la tercera columna de `poc-trace.txt` (retraso en ns entre el timestamp estampado y `os_gettime_ns()`) se mantiene acotada y **no crece monótonamente** durante los 10 minutos.

```bash
python -c "
vals = [int(l.split()[2]) for l in open(r'$env:TEMP\poc-trace.txt')]
print('bloques', len(vals))
print('primeros 100 med', sum(vals[:100])//100)
print('ultimos 100 med', sum(vals[-100:])//100)
print('max', max(vals), 'min', min(vals))
"
```

- [ ] **Step 2: A2 y A3b con la grabación por loopback**

La sonda de s107 conduce una cue de Spectra por el bridge: abre la obra, pone los puntos de bucle y
manda GO. **Nada de eso hace falta aquí**, porque la fuente del PoC arranca sola con OBS y ya está
en bucle. Lo único que se reusa es la grabación:

```powershell
$env:SPECTRA_POC_DERIVE = "$env:TEMP\poc-derived.wav"
python tools/debug/obs_audio_loopback.py --seconds 45 --out "$env:TEMP\poc-seam.wav"
```

`obs_audio_loopback.py` monta la fuente `wasapi_output_capture` con monitoring `NONE`, dispara la
grabación por obs-websocket y borra lo que crea. Sus dos trampas están escritas en su cabecera y
siguen aplicando: captura el dispositivo entero (silencio en la máquina durante la toma) y
`StopRecord` contesta antes de que el muxer cierre el archivo.

```bash
cd poc/tools && python -c "
from locate_marks import locate
import os
m = locate(os.path.join(os.environ['TEMP'], 'poc-seam.wav'), 48000)
print('entradas', len(m.entries))
print('intervalos ms', m.interval_ms)
print('costuras s', m.seams)
"
```

Y contar transitorios con `tools/debug/audio_click_meter.py`. Criterio de A2: **cero transitorios coincidentes con las costuras** que devuelve `locate`. Los de fondo se cuentan aparte y se comparan con el control sin bucle de la misma tanda.

- [ ] **Step 3: El control sin bucle, en la misma tanda**

Sin control, un recuento de fondo no significa nada: el suelo del monitoring de OBS es de 1-2 clicks por 30 s (s104, s105) y C1 no lo quita. Correr la misma toma con `loop_end` igual al final del archivo, de modo que no haya costura, y contar.

- [ ] **Step 4: A4, con la derivación apagada**

`SPECTRA_POC_DERIVE` sin poner: si no, se mide la escritura a disco además del reloj.

- Delta = CPU del proceso con la fuente del PoC sonando, menos CPU en reposo.
- Contra = el mismo delta con un `ffmpeg_source` del mismo archivo, **en tomas consecutivas**, nunca las dos sonando a la vez.

- [ ] **Step 5: A5, con el mp3**

`SPECTRA_POC_FILE` apuntando a `material-44100.mp3`, derivación puesta, y el comparador contra el wav de 44100:

```bash
cd poc/tools && python -c "
from compare_derived import compare
r = compare(r'$env:TEMP\poc-derived.wav', 'material-44100.wav', 1000, 3000, 20)
print('per loop offset:', r.per_loop_offset)
"
```

Lo que decide A5 no es que el desplazamiento sea cero —con mp3 no puede serlo, por el retardo de codificador— sino si es **el mismo en las 20 vueltas**.

---

### Task 11: Registrar los resultados

**Files:**
- Modify: `docs/archive/poc-resultados.md`

- [ ] **Step 1: Añadir la cuarta ronda**

Siguiendo el formato de las tres rondas existentes: tabla de supuesto y resultado, una fila por cada uno de A0, A1 (S1 y S2 por separado), A2, A3a, A3b, A4 y A5. Con las cifras medidas, no con adjetivos.

- [ ] **Step 2: Añadir la decisión que se sigue**

La tabla "Qué se decide con cada resultado" del spec dice qué implica cada combinación. Escribir cuál se ha dado y qué se hace a continuación.

- [ ] **Step 3: Trasladar lo que `poc/` no preserva**

`poc/` está ignorado. Si el PoC valida C, los cuatro analizadores de Python van a `tools/debug/`, porque entonces sirven al spec de C1. Si no lo valida, quedan descritos en el documento de resultados y se pierden con la carpeta, que es aceptable.

- [ ] **Step 4: Commit**

```bash
git add docs/archive/poc-resultados.md
git commit -m "docs(poc): record the fourth round, own audio decoding"
```

---

## Notas de ejecución

- **El orden importa.** La tarea 1 va primero porque un A0 rojo puede reabrir los caminos 1 y 4 de s107, y eso es una decisión de diseño que no debe tomarse a mitad de la implementación.
- **La tarea 8 paso 5 es una puerta.** Si A3a no sale exacto, el defecto es del PoC y hay que arreglarlo antes de medir en vivo: cualquier medición posterior estaría midiendo nuestro error además del de OBS.
- **Nada de esto entra en el repo salvo `docs/archive/poc-resultados.md`.**

## Huecos corregidos en la revisión del plan

| # | Hueco | Corrección |
|---|---|---|
| G1 | **La derivación y la referencia estaban en tasas distintas**: el tap se tomaba tras el remuestreo (48000) y `expected_concat` lee el archivo a la suya. Con material a 44100 la comparación era basura, y A5 entero no se podía medir | El tap se toma **antes** del remuestreo, en el dominio del archivo, que es donde el spec define "precisión de muestra". Cabecera del wav a `file.rate` |
| G2 | **`compare()` exigía longitudes iguales**, pero la derivación crece mientras OBS esté abierto: toda toma real habría dado no-exacto | Juzga el prefijo de N vueltas; `short_by` distingue "se paró antes" de "está mal". Dos tests nuevos |
| G3 | El sink del bus se decidía por `obs_source_get_name` dentro de `create`, apoyándose en que libobs ya haya puesto el nombre — suposición no verificada | Se decide por un ajuste `sink` pasado explícitamente en las settings |
| G4 | **Granularidad del temporizador de Windows**: bloques de 21,3 ms contra un `sleep` de ~15,6 ms de resolución. A1 podía fallar por el planificador y no por OBS | `timeBeginPeriod(1)` mientras el hilo vive, y `winmm` enlazado |
| G5 | **Un test mentía sobre lo que comprobaba**: decía verificar discontinuidad de contenido y solo afirmaba que dos muestras estaban cerca de cero, cosa que pasa en cualquier concatenación mal hecha | Afirma la invariante real: la muestra anterior a la costura es la última de la región y la siguiente es la primera |
| G6 | Si OBS moría sin cerrar limpio, la cabecera del wav derivado quedaba sin parchear y la toma entera se perdía | Se parchea cada 256 bloques (~5,5 s) además de al destruir |
| G7 | Las sondas de s107 vivían solo en un scratchpad temporal | Paso 0 de la tarea 1 las copia, con alternativa escrita si ya no están |
| G8 | `<grabacion>.wav` era un marcador de posición, y "reapuntar la sonda" no decía cómo | Comandos concretos. Y sale que **la sonda de s107 no hace falta**: conducía una cue por el bridge, y la fuente del PoC arranca sola en bucle |
| G9 | El búfer de entrada estaba dimensionado a `kBlock*2`, que desborda con un archivo a 96 kHz | Dimensionado por la razón de tasas |

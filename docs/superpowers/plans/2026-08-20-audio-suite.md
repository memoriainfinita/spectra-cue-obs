# Suite de pruebas de audio — plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** una suite interna que mide el audio del producto dentro de OBS en una sola sesión, da cada criterio con su margen, y sirve de red de regresión al tocar el motor o añadir tipos de cue.

**Architecture:** un proceso de OBS por tanda, varios escenarios dentro, un informe. El corredor es lo único que sabe de procesos y de buses; el escenario solo crea y borra cues. La derivación se trocea por la longitud leída del archivo antes de cada escenario, y los criterios que salen del log se acotan por ventana de reloj de pared.

**Tech Stack:** Python 3 (banco y corredor), CDP contra el panel de OBS, C++17 (el porte del pan), Catch2 (tests de host), pytest (tests del banco).

**Spec:** `docs/superpowers/specs/2026-08-20-audio-suite-design.md`

## Global Constraints

- Los buses son de la sesión: los crea el corredor una vez y nadie los destruye hasta cerrar. El tap se crea con el bus (`real_obs_backend.cpp:386`) y el archivo se nombra por el nombre del bus abierto con `"wb"`; recrear un bus trunca la derivación.
- El escenario borra **las cues** que creó, nunca buses.
- Un criterio que no se pudo medir sale **no medido**, nunca pasado.
- Con fallo y no-medido a la vez, el código de salida es el del fallo.
- Ningún umbral sin origen: cada uno lleva qué sesión lo midió y en qué máquina.
- Ninguna tanda se commitea como referencia. Los artefactos van a `%TEMP%`.
- El test de un instrumento se hace contra una respuesta conocida, nunca contra su propia salida (s121, `locate_mix`).
- Comandos de test: `python -m pytest tools/audio_bench -q` (83 casos hoy, ~72 s) y el runner de C++ del host.
- Sin nombres de producto ajenos en comentarios de código.

---

### Task 1: El pan por fuente, portado a la cadena de C1

Hoy, con `SPECTRA_C1=1`, el pan de una cue de vídeo no suena: el camino viejo lee
`obs_source_get_balance_value` (`real_obs_backend.cpp:649`) y el de C1 aplica solo ganancia antes de
`push_foreign`. `RealObsBackend` no es testeable con los fakes del host, así que la aritmética sale
a una función pura —el mismo movimiento que hizo `c1_tap_from_env`— y esa sí se prueba.

**Files:**
- Create: `host/src/member_gain.h`
- Modify: `host/src/real_obs_backend.cpp:617-645`
- Test: `host/tests/test_member_gain.cpp`
- Modify: `host/CMakeLists.txt` (añadir el test a la suite del host)

**Interfaces:**
- Produces: `spectra::host::member_channel_gain(float gain, float balance_native, std::size_t ch) -> float`, con `balance_native` en el 0..1 que devuelve libobs y `ch` 0 = L, 1 = R.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <member_gain.h>

using spectra::host::member_channel_gain;

TEST_CASE("centred balance leaves both channels at the plain gain") {
    REQUIRE(member_channel_gain(0.5f, 0.5f, 0) == Catch::Approx(0.5f));
    REQUIRE(member_channel_gain(0.5f, 0.5f, 1) == Catch::Approx(0.5f));
}

TEST_CASE("full left silences the right channel and leaves the left alone") {
    REQUIRE(member_channel_gain(1.0f, 0.0f, 0) == Catch::Approx(1.0f));
    REQUIRE(member_channel_gain(1.0f, 0.0f, 1) == Catch::Approx(0.0f));
}

TEST_CASE("full right silences the left channel") {
    REQUIRE(member_channel_gain(1.0f, 1.0f, 0) == Catch::Approx(0.0f));
    REQUIRE(member_channel_gain(1.0f, 1.0f, 1) == Catch::Approx(1.0f));
}

TEST_CASE("half left attenuates the right side by half") {
    REQUIRE(member_channel_gain(1.0f, 0.25f, 0) == Catch::Approx(1.0f));
    REQUIRE(member_channel_gain(1.0f, 0.25f, 1) == Catch::Approx(0.5f));
}

// Channels past the stereo pair carry no balance: attenuating a centre or an
// LFE channel by a stereo control would move audio nobody panned.
TEST_CASE("channels beyond the stereo pair take the gain untouched") {
    REQUIRE(member_channel_gain(0.75f, 0.0f, 2) == Catch::Approx(0.75f));
}
```

- [ ] **Step 2: Run test to verify it fails**

Compilar la suite del host. Expected: FAIL, `member_gain.h` no existe.

- [ ] **Step 3: Write minimal implementation**

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>

namespace spectra::host {

// Per-channel gain of one bus member: its send gain with the source's own pan
// folded in. Split out of the capture callback so the arithmetic can be tested
// without libobs, the same way c1_tap_from_env is.
//
// balance_native is what libobs stores: 0..1 with 0.5 centred. Panning
// attenuates the opposite side and never boosts the near one, so a hard pan
// cannot clip what was already at full scale.
inline float member_channel_gain(float gain, float balance_native, std::size_t ch) {
    const float bal = balance_native * 2.0f - 1.0f;
    if (ch == 0) return gain * (bal > 0.0f ? 1.0f - bal : 1.0f);
    if (ch == 1) return gain * (bal < 0.0f ? 1.0f + bal : 1.0f);
    return gain;
}

}   // namespace spectra::host
```

Añadir `test_member_gain.cpp` a la lista de fuentes de la suite del host en `host/CMakeLists.txt`,
junto a los demás `test_*.cpp`.

- [ ] **Step 4: Run test to verify it passes**

Compilar y correr la suite del host. Expected: PASS, y el total sube de 626 a 631 casos.

- [ ] **Step 5: Use it on the C1 path**

En `real_obs_backend.cpp`, dentro de la rama `if (c1_enabled())` de `on_member_audio`, sustituir el
escalado por ganancia sola. Queda así:

```cpp
    if (c1_enabled()) {
        // With the tap open this is only the door foreign audio comes in
        // through: the clock pulls, mixes and emits. Video cues keep arriving
        // here for as long as they are decoded by a media source.
        const float g = master * ctx->gain.load();
        const float bal = obs_source_get_balance_value(source);
        const std::size_t nch = ctx->self->mix_channels_;
        const float* in[MAX_AUDIO_CHANNELS] = {};
        for (std::size_t ch = 0; ch < nch; ++ch)
            in[ch] = reinterpret_cast<const float*>(audio->data[ch]);
        bool unity = true;
        for (std::size_t ch = 0; ch < nch && unity; ++ch)
            unity = member_channel_gain(g, bal, ch) == 1.0f;
        if (!unity) {
            const float* scaled[MAX_AUDIO_CHANNELS] = {};
            for (std::size_t ch = 0; ch < nch; ++ch) {
                auto& buf = ctx->member->scaled[ch];
                if (buf.size() < audio->frames) buf.resize(audio->frames);
                const float cg = member_channel_gain(g, bal, ch);
                for (std::uint32_t i = 0; i < audio->frames; ++i)
                    buf[i] = in[ch] ? in[ch][i] * cg : 0.0f;
                scaled[ch] = buf.data();
            }
            ctx->self->clock_.push_foreign(ctx->member, scaled, audio->frames);
            return;
        }
        ctx->self->clock_.push_foreign(ctx->member, in, audio->frames);
        return;
    }
```

Añadir `#include <member_gain.h>` a las inclusiones del archivo.

- [ ] **Step 6: Rebuild the plugin and confirm the build is clean**

Compilar `spectra-obs` y **filtrar la salida por `": error"`**, nunca mirar solo la última línea: en
s121 un recorte a la última línea escondió un error de compilación y se midió un binario viejo
durante tres vueltas.

- [ ] **Step 7: Commit**

```bash
git add host/src/member_gain.h host/src/real_obs_backend.cpp host/tests/test_member_gain.cpp host/CMakeLists.txt
git commit -m "fix(audio): a video cue's pan was silent on the new chain"
```

---

### Task 2: Retirar el camino viejo

Es la tarea 20 de `docs/superpowers/plans/2026-08-19-c1-audio-engine.md`. **No se repite aquí**: se
ejecuta la de aquel plan, que ya la detalla. Lo que este plan añade son dos condiciones.

**Files:** los que liste la tarea 20 de aquel plan, más `host/data/ui/waveform_peaks.mjs`.

- [ ] **Step 1: Confirm Task 1 landed first**

El pan tiene que estar portado antes de cortar. Si no, el escenario 6 nace midiendo un agujero
conocido y la suite certificaría un defecto.

- [ ] **Step 2: Execute task 20 of the C1 plan**

Caen el grifo `SPECTRA_C1`, la mitad mezcladora de `on_member_audio`, y en la UI `mixdown`,
`computePeaks` y `computePeaksRange` de `waveform_peaks.mjs`.

`on_member_audio` **no desaparece**: sigue siendo la puerta del audio ajeno. Lo que se retira es su
rama de mezcla, la que hoy corre cuando el grifo está cerrado.

- [ ] **Step 3: Keep SPECTRA_DERIVE**

Deja de ser grifo temporal del banco y pasa a ser la instrumentación de la que vive la suite.
Documentarlo así en `docs/build-notes.md`, sustituyendo la frase que hoy dice que el grifo de C1 es
temporal.

- [ ] **Step 4: Run both suites**

`python -m pytest tools/audio_bench -q` y la suite de C++ del host. Expected: PASS las dos, con los
casos del grifo (`test_audio_cue_c1.cpp`) retirados junto con el grifo.

- [ ] **Step 5: Commit**

```bash
git commit -am "refactor(audio): the old mixing path is gone"
```

---

### Task 3: Ventana temporal para los lectores de log

Los criterios que salen del log se cuentan hoy sobre todo el texto, lo que en una sesión compartida
no es atribuible a ningún escenario. Las líneas de OBS llevan `HH:MM:SS.mmm`.

**Files:**
- Create: `tools/audio_bench/log_window.py`
- Test: `tools/audio_bench/test_log_window.py`

**Interfaces:**
- Produces: `slice_log(text: str, start: str, end: str) -> str`, con `start` y `end` en `"HH:MM:SS.mmm"`. Devuelve las líneas cuya marca cae en `[start, end]`. Las líneas sin marca legible pertenecen a la última marca vista.

- [ ] **Step 1: Write the failing test**

```python
import pytest

from log_window import slice_log

LOG = ("07:00:24.329: CPU Name: whatever\n"
       "07:00:26.982: adding 21 milliseconds of audio buffering, total 21\n"
       "07:00:29.157: adding 21 milliseconds of audio buffering, total 42\n"
       "07:00:31.000: Restarting source audio\n")


def test_a_window_keeps_only_the_lines_inside_it():
    out = slice_log(LOG, "07:00:26.000", "07:00:30.000")
    assert out.count("audio buffering") == 2
    assert "Restarting" not in out
    assert "CPU Name" not in out


def test_the_bounds_are_inclusive():
    out = slice_log(LOG, "07:00:26.982", "07:00:26.982")
    assert out.strip().endswith("total 21")


def test_an_empty_window_yields_nothing_rather_than_everything():
    # The failure that matters: a window that matches no line must not fall
    # back to the whole log, which would read as a clean count off the wrong
    # session and would be believed.
    assert slice_log(LOG, "08:00:00.000", "08:00:01.000") == ""


def test_a_continuation_line_belongs_to_the_stamp_above_it():
    # OBS wraps some records across lines; the tail carries no stamp of its
    # own and dropping it would lose half a record.
    log = ("07:00:26.982: audio settings reset:\n"
           "\tmax buffering:   960 milliseconds\n"
           "07:00:40.000: later\n")
    out = slice_log(log, "07:00:26.000", "07:00:27.000")
    assert "max buffering" in out
    assert "later" not in out


def test_a_leading_line_without_any_stamp_is_dropped():
    assert slice_log("\tno stamp yet\n07:00:26.982: in\n",
                     "07:00:26.000", "07:00:27.000").strip() == "07:00:26.982: in"
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_log_window.py -q`
Expected: FAIL, no existe `log_window`.

- [ ] **Step 3: Write minimal implementation**

```python
# SPDX-License-Identifier: GPL-3.0
"""The stretch of an OBS log that belongs to one scenario.

A batch runs several scenarios inside one OBS process, so the counts that come
off the log -- restarts, buffering, dry stretches, prefetch slack, bus peak --
are not attributable to any of them without this. Every OBS record starts with
HH:MM:SS.mmm; the wrapped tail of a record carries no stamp and belongs to the
stamp above it.

An empty result is a real answer. Falling back to the whole log when the window
matches nothing would report a clean count taken off somebody else's stretch.
"""
import re

_STAMP = re.compile(r"^(\d{2}:\d{2}:\d{2}\.\d{3}):")


def slice_log(text, start, end):
    out, keeping = [], False
    for line in text.splitlines(keepends=True):
        m = _STAMP.match(line)
        if m:
            keeping = start <= m.group(1) <= end
        elif not out:
            keeping = False
        if keeping:
            out.append(line)
    return "".join(out)
```

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_log_window.py -q`
Expected: PASS, 5 casos.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/log_window.py tools/audio_bench/test_log_window.py
git commit -m "feat(bench): a log window so one session can hold several scenarios"
```

---

### Task 4: La guarda de ganancia, por criterio y no por toma

`unity_gain_problems` invalida hoy la toma entera si la ganancia no es 1.0. Los escenarios de
envolventes y de encaminamiento tienen ganancia distinta de la unidad por definición.

**Files:**
- Modify: `tools/audio_bench/take_guards.py`
- Test: `tools/audio_bench/test_take_guards.py`

**Interfaces:**
- Produces: `blocks_exactness(params: dict) -> list[str]`, los motivos por los que este cue impide una comparación exacta. Lista vacía = no impide nada.
- `unity_gain_problems` se conserva con su firma y su conducta: `take_loop_region.py` lo usa y sigue vivo hasta la tarea 19.

- [ ] **Step 1: Write the failing test**

```python
from take_guards import blocks_exactness


def test_unity_gain_blocks_nothing():
    assert blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "gain": 1.0}]}) == []


def test_a_volume_below_unity_blocks_exactness():
    out = blocks_exactness({"volume": 0.5, "sends": [{"bus": "main", "gain": 1.0}]})
    assert len(out) == 1
    assert "0.5" in out[0]


def test_a_send_trim_blocks_exactness():
    out = blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "gain": 0.25}]})
    assert len(out) == 1
    assert "0.25" in out[0]


def test_an_automation_lane_on_volume_blocks_exactness():
    # A fade is a gain that moves. The take is valid; what it cannot carry is a
    # sample-for-sample comparison against the file.
    out = blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "gain": 1.0}],
                            "automation": [{"target": "volume", "points": [[0, 0.0]]}]})
    assert len(out) == 1
    assert "volume" in out[0]


def test_an_automation_lane_on_another_target_does_not_block_it():
    out = blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "gain": 1.0}],
                            "automation": [{"target": "rate", "points": [[0, 1.0]]}]})
    assert out == []


def test_absent_keys_are_problems_rather_than_passes():
    # The configuration that looks compliant because nobody set it.
    assert blocks_exactness({}) != []
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_take_guards.py -q`
Expected: FAIL, `blocks_exactness` no existe.

- [ ] **Step 3: Write minimal implementation**

Añadir a `take_guards.py`, dejando `unity_gain_problems` como está:

```python
def blocks_exactness(params):
    """Why this cue's gain rules out a sample-for-sample comparison.

    Split from unity_gain_problems, which speaks for a whole take: a batch runs
    fades and bus trims on purpose, and those scenarios are valid takes that
    simply cannot carry C6 or C7. Empty list = nothing in the way.

    Absent keys are problems, not passes, for the same reason as above: the
    configuration nobody set reads as compliant.
    """
    problems = unity_gain_problems(params)
    for lane in params.get("automation", []):
        if lane.get("target") in ("volume", "pan"):
            problems.append(f"an automation lane moves {lane['target']}")
    return problems
```

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_take_guards.py -q`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/take_guards.py tools/audio_bench/test_take_guards.py
git commit -m "feat(bench): the gain guard speaks per criterion, not per take"
```

---

### Task 5: Trocear la derivación por longitud leída

**Files:**
- Create: `tools/audio_bench/derivation_slice.py`
- Test: `tools/audio_bench/test_derivation_slice.py`

**Interfaces:**
- Produces: `frames_now(path: str) -> int`, muestras que el wav declara **ahora** en su cabecera; `0` si el archivo aún no existe.
- Produces: `slice_from(path: str, first_frame: int, out_path: str) -> str`, escribe el trozo desde `first_frame` hasta el final y devuelve `out_path`.
- Produces: `derivation_path(base: str, bus_display_name: str) -> str`, el archivo que el tap abre para ese bus.

- [ ] **Step 1: Write the failing test**

```python
import array
import os
import wave

import pytest

from derivation_slice import derivation_path, frames_now, slice_from

RATE = 48000


def _write(path, samples):
    with wave.open(str(path), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())


def test_a_missing_file_reads_as_zero_rather_than_raising():
    # The tap is created with the bus, so the runner may look before the first
    # block was ever written. Zero is the truthful origin there.
    assert frames_now("no-such-derivation.wav") == 0


def test_frames_now_reads_what_the_header_declares(tmp_path):
    p = tmp_path / "d.wav"
    _write(p, [0] * 1000)
    assert frames_now(str(p)) == 1000


def test_a_slice_starts_where_it_was_asked_to(tmp_path):
    p = tmp_path / "d.wav"
    _write(p, list(range(100, 400)))
    out = slice_from(str(p), 250, str(tmp_path / "s.wav"))
    with wave.open(out) as w:
        got = array.array("h")
        got.frombytes(w.readframes(w.getnframes()))
    assert len(got) == 50
    assert got[0] == 350


def test_a_slice_past_the_end_is_empty_rather_than_the_whole_file(tmp_path):
    # The failure this guards: an origin past the end silently yielding the
    # file from sample 0 would hand the previous scenario's audio to this one
    # and read as a clean measurement.
    p = tmp_path / "d.wav"
    _write(p, [7] * 100)
    out = slice_from(str(p), 500, str(tmp_path / "s.wav"))
    with wave.open(out) as w:
        assert w.getnframes() == 0


def test_the_slice_keeps_the_rate_of_the_source(tmp_path):
    p = tmp_path / "d.wav"
    _write(p, [1] * 10)
    out = slice_from(str(p), 0, str(tmp_path / "s.wav"))
    with wave.open(out) as w:
        assert w.getframerate() == RATE


def test_the_derivation_is_named_after_the_bus_source_not_its_id():
    # The bus the show calls "main" reaches libobs as a source named
    # "Spectra Bus: Main" (bus_manager.cpp), and the tap names its file after
    # THAT. Building the path from the id would look for a file nobody writes,
    # and every criterion would come back unmeasured with no clue why.
    assert derivation_path("d", "Spectra Bus: Main") == "d-Spectra Bus_ Main.wav"


def test_every_character_windows_forbids_is_replaced():
    # A colon opens an alternate data stream, and what stays on disk is a
    # zero-byte file that reads exactly like a tap that never wrote
    # (derivation_tap.h).
    assert derivation_path("d", 'a<b>c:d"e/f\\g|h?i*j') == "d-a_b_c_d_e_f_g_h_i_j.wav"
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_derivation_slice.py -q`
Expected: FAIL, no existe `derivation_slice`.

- [ ] **Step 3: Write minimal implementation**

```python
# SPDX-License-Identifier: GPL-3.0
"""Which stretch of a bus's derivation belongs to one scenario.

A batch keeps one OBS process and one derivation per bus, growing across every
scenario. The origin of a scenario's stretch is how long the file was just
before it fired -- a fact read off the file, not a count of seconds.

This works because the tap patches the wav header and flushes on every write
(derivation_tap.h), so the declared length is live truth rather than something
that only settles when OBS closes.

Locating by mark instead was tried on paper and does not hold: head_origin
returns the FIRST head mark in the file and locate only scans the first 90 s,
so every scenario after the first would land on the first one's mark.
"""
import array
import os
import wave


_FORBIDDEN = '<>:"/\\|?*'


def derivation_path(base, bus_display_name):
    """The file the tap opens for one bus.

    Mirrors derivation_file_name in derivation_tap.h, including the sanitising:
    bus names are not path components, and the default one carries a colon.

    The argument is the bus's SOURCE name ("Spectra Bus: Main"), not the id the
    show uses ("main"). They are different fields (bus_manager.cpp), and
    building this from the id yields a path nobody ever writes.
    """
    safe = "".join("_" if ch in _FORBIDDEN else ch for ch in bus_display_name)
    return f"{base}-{safe}.wav"


def frames_now(path):
    if not os.path.exists(path):
        return 0
    try:
        with wave.open(path) as w:
            return w.getnframes()
    except (wave.Error, EOFError):
        # A header caught mid-patch. Zero, not a guess: a wrong origin is worse
        # than a late one, and the caller reads again.
        return 0


def slice_from(path, first_frame, out_path):
    with wave.open(path) as w:
        rate, chans, width = w.getframerate(), w.getnchannels(), w.getsampwidth()
        total = w.getnframes()
        start = min(first_frame, total)
        w.setpos(start)
        frames = w.readframes(total - start)
    with wave.open(out_path, "w") as o:
        o.setnchannels(chans)
        o.setsampwidth(width)
        o.setframerate(rate)
        o.writeframes(frames)
    return out_path
```

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_derivation_slice.py -q`
Expected: PASS, 7 casos.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/derivation_slice.py tools/audio_bench/test_derivation_slice.py
git commit -m "feat(bench): a scenario's stretch of the derivation, by read length"
```

---

### Task 6: Umbrales con origen y margen

**Files:**
- Create: `tools/audio_bench/bounds.py`
- Test: `tools/audio_bench/test_bounds.py`

**Interfaces:**
- Produces: `Bound(limit, direction, origin)` con `direction` en `("max", "min", "exact")`; `limit=None` = umbral pendiente.
- Produces: `judge(measured, bound) -> Reading`, con `Reading(status, measured, limit, margin, origin)` y `status` en `("pass", "fail", "unmeasured")`.

- [ ] **Step 1: Write the failing test**

```python
import pytest

from bounds import Bound, judge


def test_a_value_under_a_max_passes_and_reports_its_slack():
    r = judge(3.0, Bound(limit=10.0, direction="max", origin="s120 novena tanda"))
    assert r.status == "pass"
    assert r.margin == pytest.approx(7.0)
    assert r.origin == "s120 novena tanda"


def test_a_value_over_a_max_fails_and_reports_how_far_over():
    r = judge(12.0, Bound(limit=10.0, direction="max", origin="s120"))
    assert r.status == "fail"
    assert r.margin == pytest.approx(-2.0)


def test_a_value_at_the_limit_passes_with_no_slack():
    r = judge(10.0, Bound(limit=10.0, direction="max", origin="s120"))
    assert r.status == "pass"
    assert r.margin == pytest.approx(0.0)


def test_a_min_bound_reads_the_other_way_round():
    r = judge(480.0, Bound(limit=100.0, direction="min", origin="s121"))
    assert r.status == "pass"
    assert r.margin == pytest.approx(380.0)


def test_an_exact_bound_has_no_margin_to_speak_of():
    r = judge(0, Bound(limit=0, direction="exact", origin="s120"))
    assert r.status == "pass"
    assert r.margin is None
    assert judge(1, Bound(limit=0, direction="exact", origin="s120")).status == "fail"


def test_a_pending_bound_is_unmeasured_and_never_a_pass():
    # The whole reason this type exists: a criterion with no threshold yet must
    # not disappear from the table and read as a pass.
    r = judge(3.0, Bound(limit=None, direction="max", origin="[PENDIENTE]"))
    assert r.status == "unmeasured"
    assert r.measured == 3.0


def test_a_measurement_that_never_happened_is_unmeasured_too():
    r = judge(None, Bound(limit=10.0, direction="max", origin="s120"))
    assert r.status == "unmeasured"
    assert r.margin is None
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_bounds.py -q`
Expected: FAIL, no existe `bounds`.

- [ ] **Step 3: Write minimal implementation**

```python
# SPDX-License-Identifier: GPL-3.0
"""What a criterion is judged against, and how much room it had.

The report gives margin rather than a bare verdict: a criterion that passes by a
hair and one that passes with ten times the room say the same word and are not
the same health, and it is the room that transfers to another machine.

Every limit carries where it came from. A threshold without an origin is a made
up number that nobody can tell demanding from generous three months later.
"""
from dataclasses import dataclass
from typing import Optional


@dataclass(frozen=True)
class Bound:
    limit: Optional[float]     # None = still to be measured
    direction: str             # "max", "min" or "exact"
    origin: str                # which session measured it, on which machine


@dataclass(frozen=True)
class Reading:
    status: str                # "pass", "fail" or "unmeasured"
    measured: Optional[float]
    limit: Optional[float]
    margin: Optional[float]    # room left; negative when over. None when it has no meaning
    origin: str


def judge(measured, bound):
    if measured is None or bound.limit is None:
        return Reading("unmeasured", measured, bound.limit, None, bound.origin)
    if bound.direction == "exact":
        status = "pass" if measured == bound.limit else "fail"
        return Reading(status, measured, bound.limit, None, bound.origin)
    if bound.direction == "max":
        margin = bound.limit - measured
    else:
        margin = measured - bound.limit
    return Reading("pass" if margin >= 0 else "fail",
                   measured, bound.limit, margin, bound.origin)
```

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_bounds.py -q`
Expected: PASS, 7 casos.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/bounds.py tools/audio_bench/test_bounds.py
git commit -m "feat(bench): thresholds that carry their origin and report margin"
```

---

### Task 7: El informe, en texto y en JSON

**Files:**
- Create: `tools/audio_bench/report.py`
- Test: `tools/audio_bench/test_report.py`

**Interfaces:**
- Consumes: `Reading` de `bounds`.
- Produces: `render_text(header: dict, rows: list) -> str`; `to_json(header, rows) -> dict`; `compare(a: dict, b: dict) -> str`; `exit_code(rows) -> int` (0 todo pasado, 1 algún fallo, 2 sin fallos pero con no medidos).
- `rows` es una lista de `(scenario_name, criterion_name, Reading)`.

- [ ] **Step 1: Write the failing test**

```python
import pytest

from bounds import Bound, judge
from report import compare, exit_code, render_text, to_json

HEADER = {"obs": "32.2.1", "dll": "2026-08-20 06:46", "machine": "box-a",
          "seconds": 154.0, "dll_current": True}


def _rows():
    return [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120"))),
            ("loop", "C6 exact", judge(1, Bound(0, "exact", "s120"))),
            ("mix", "C7 mix", judge(None, Bound(None, "max", "[PENDIENTE]")))]


def test_the_text_names_every_criterion_with_its_origin():
    out = render_text(HEADER, _rows())
    assert "C2 period" in out and "s120" in out
    assert "32.2.1" in out


def test_the_text_says_unmeasured_rather_than_leaving_a_blank():
    out = render_text(HEADER, _rows())
    assert "no medido" in out


def test_a_failure_outranks_an_unmeasured_in_the_exit_code():
    # A red hidden behind "some measurements are missing" is a red nobody looks
    # at.
    assert exit_code(_rows()) == 1


def test_unmeasured_alone_has_its_own_code():
    rows = [("mix", "C7 mix", judge(None, Bound(None, "max", "[PENDIENTE]")))]
    assert exit_code(rows) == 2


def test_all_green_is_zero():
    rows = [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120")))]
    assert exit_code(rows) == 0


def test_json_round_trips_through_compare():
    a = to_json(HEADER, [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120")))])
    b = to_json(HEADER, [("loop", "C2 period", judge(2000.4, Bound(2000.5, "max", "s120")))])
    out = compare(a, b)
    assert "C2 period" in out


def test_compare_names_what_only_one_side_has():
    a = to_json(HEADER, [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120")))])
    b = to_json(HEADER, [("video", "sync", judge(1.0, Bound(5.0, "max", "s123")))])
    out = compare(a, b)
    assert "desaparecido" in out and "aparecido" in out


def test_compare_warns_when_the_headers_do_not_match():
    # Two batches on different OBS builds are not the same measurement, and the
    # numbers underneath must not be read as a trend.
    a = to_json(HEADER, _rows())
    b = to_json({**HEADER, "obs": "33.0.0"}, _rows())
    out = compare(a, b)
    assert out.splitlines()[0].startswith("AVISO")
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_report.py -q`
Expected: FAIL, no existe `report`.

- [ ] **Step 3: Write minimal implementation**

```python
# SPDX-License-Identifier: GPL-3.0
"""What a batch says, to a person and to the next batch.

Two batches are comparable only if the header matches: OBS build, dll date and
machine. Without that, two reports from different days are two different things
believing themselves the same.
"""
from dataclasses import asdict

_HEADER_KEYS = ("obs", "dll", "machine")


def _status_text(r):
    if r.status == "unmeasured":
        return "no medido"
    room = "" if r.margin is None else f"  margen {r.margin:+.4g}"
    return f"{'OK' if r.status == 'pass' else 'FALLO'}{room}"


def render_text(header, rows):
    out = [f"OBS {header['obs']}  dll {header['dll']}  "
           f"maquina {header['machine']}  {header['seconds']:.1f} s"]
    if not header.get("dll_current", True):
        out.append("AVISO: el dll desplegado es mas viejo que el ultimo C++ tocado")
    out.append("")
    for scenario, criterion, r in rows:
        measured = "-" if r.measured is None else f"{r.measured:.6g}"
        limit = "-" if r.limit is None else f"{r.limit:.6g}"
        out.append(f"{scenario:<12} {criterion:<22} {measured:>12} "
                   f"/ {limit:<12} {_status_text(r):<24} {r.origin}")
    return "\n".join(out) + "\n"


def to_json(header, rows):
    return {"header": dict(header),
            "rows": [{"scenario": s, "criterion": c, **asdict(r)}
                     for s, c, r in rows]}


def exit_code(rows):
    statuses = {r.status for _, _, r in rows}
    if "fail" in statuses:
        return 1
    if "unmeasured" in statuses:
        return 2
    return 0


def compare(a, b):
    out = []
    diff = [k for k in _HEADER_KEYS if a["header"].get(k) != b["header"].get(k)]
    if diff:
        out.append("AVISO: las cabeceras difieren en " + ", ".join(diff)
                   + "; los numeros de abajo no son una tendencia")
    left = {(r["scenario"], r["criterion"]): r for r in a["rows"]}
    right = {(r["scenario"], r["criterion"]): r for r in b["rows"]}
    for key in sorted(set(left) | set(right)):
        name = f"{key[0]} / {key[1]}"
        if key not in right:
            out.append(f"{name}: desaparecido")
        elif key not in left:
            out.append(f"{name}: aparecido")
        else:
            lm, rm = left[key]["margin"], right[key]["margin"]
            if lm is None or rm is None:
                out.append(f"{name}: {left[key]['status']} -> {right[key]['status']}")
            else:
                out.append(f"{name}: margen {lm:+.4g} -> {rm:+.4g} ({rm - lm:+.4g})")
    return "\n".join(out) + "\n"
```

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_report.py -q`
Expected: PASS, 8 casos.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/report.py tools/audio_bench/test_report.py
git commit -m "feat(bench): the batch report, in text and in json"
```

---

### Task 8: La sesión de OBS, sacada de la toma

`launch_obs` y `close_obs` viven hoy dentro de `take_loop_region.py` y son lo único suyo que el
corredor necesita. Salen tal cual, sin cambiar de conducta, y la toma pasa a usarlas.

**Files:**
- Create: `tools/audio_bench/obs_session.py`
- Modify: `tools/audio_bench/take_loop_region.py:95-168`
- Test: `tools/audio_bench/test_obs_session.py`

**Interfaces:**
- Produces: `launch(derive_base: str, env_extra: dict) -> (proc, log_path)`; `close(proc) -> bool`; `newest_log(exclude: set) -> str|None`; `bridge_ready(log_text: str) -> bool`.

- [ ] **Step 1: Write the failing test**

Solo lo que es puro. El arranque y el cierre se prueban usándolos: la toma de hoy sigue corriendo
sobre ellos, y si se rompen no arranca.

```python
from obs_session import bridge_ready


def test_the_marker_line_means_the_bridge_is_up():
    assert bridge_ready("07:00:26.000: spectra: bridge on 4470\n")


def test_a_log_without_the_marker_is_not_ready():
    # Waiting on a fixed sleep instead was tried and lost a take: the scene
    # collection load is what brings the bridge up and it takes no constant
    # time.
    assert not bridge_ready("07:00:24.329: CPU Name: whatever\n")


def test_a_partial_marker_does_not_count():
    assert not bridge_ready("07:00:26.000: spectra: bridge\n")
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_obs_session.py -q`
Expected: FAIL, no existe `obs_session`.

- [ ] **Step 3: Move the code**

Crear `obs_session.py` con `OBS_EXE`, `LOGDIR`, `READY`, `newest_log`, `bridge_ready`, `launch` y
`close`, copiando el cuerpo de `launch_obs` y `close_obs` de `take_loop_region.py` **sin cambiarlo**,
salvo dos cosas:

- `launch` toma `env_extra: dict` en vez de los parámetros `loop_debug` y `c1`, y lo aplica sobre el
  entorno ya limpiado de `SPECTRA_*`. El limpiado se queda: variables de un lanzamiento anterior
  sobreviven en el arnés y una toma salió una vez en una configuración que nadie pidió.
- `bridge_ready(text)` sale como función propia, que es lo que el test puede sujetar.

`launch` conserva la comprobación de que no hay un OBS ya corriendo, la espera al marcador y la
espera al objetivo CDP con título "Spectra". `close` conserva las tres esperas escaladas y el
`CloseMainWindow`, nunca un kill.

- [ ] **Step 4: Point the take at it**

En `take_loop_region.py`, borrar `launch_obs`, `close_obs`, `newest_log`, `OBS_EXE`, `LOGDIR` y
`READY`, e importar de `obs_session`. La llamada queda:

```python
    env_extra = {"SPECTRA_LOOP_DEBUG": loop_debug}
    if args.c1:
        env_extra["SPECTRA_C1"] = "1"
    proc, log = launch("" if args.no_derive else derive_base, env_extra)
```

Si la tarea 2 ya cayó, `SPECTRA_C1` ya no existe y solo queda `SPECTRA_LOOP_DEBUG`.

- [ ] **Step 5: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS, con los 3 casos nuevos.

- [ ] **Step 6: Commit**

```bash
git add tools/audio_bench/obs_session.py tools/audio_bench/test_obs_session.py tools/audio_bench/take_loop_region.py
git commit -m "refactor(bench): the OBS session comes out of the take"
```

---

### Task 9: El contrato de escenario y su registro

**Files:**
- Create: `tools/audio_bench/scenarios/__init__.py`
- Create: `tools/audio_bench/scenarios/base.py`
- Test: `tools/audio_bench/test_scenarios_registry.py`

**Interfaces:**
- Produces: `Scenario`, con `name`, `material()`, `build(panel)`, `duration()`, `criteria`, `bounds`, `teardown(panel)`.
- Produces: `ORDER: list[Scenario]` y `select(only: str|None) -> list[Scenario]`.
- `criteria` es una lista de `Criterion(name, reader, bus)`, con `bus` el nombre del bus del que se lee.

- [ ] **Step 1: Write the failing test**

Solo lo que vale con el registro todavía vacío. Las comprobaciones que recorren `ORDER` llegan en la
tarea 11, con el primer escenario: escritas ahora, `ORDER[0]` reventaría con `IndexError`, que no es
lo mismo que pasar.

```python
import pytest

from scenarios import ORDER, select
from scenarios.base import Criterion, Scenario


def test_the_registry_is_a_list_so_the_order_is_the_one_written():
    # Not a scan of the directory: the order matters -- the buffer scenario runs
    # first and in its own process -- and an order that depends on how the
    # filesystem lists a directory is an order that changes by itself.
    assert isinstance(ORDER, list)


def test_only_with_an_unknown_name_raises_rather_than_running_everything():
    # Running the whole batch because a name was mistyped costs minutes and
    # reads as if the requested scenario had passed.
    with pytest.raises(SystemExit):
        select("no-such-scenario")


def test_no_only_runs_them_all_in_order():
    assert [s.name for s in select(None)] == [s.name for s in ORDER]


def test_a_scenario_never_declares_a_criterion_without_a_bound():
    # Built here rather than taken from the registry, so this holds from the
    # first task instead of waiting for a scenario to exist.
    sc = Scenario(name="x", criteria=[Criterion("c", lambda *a: 0.0, "main")],
                  bounds={})
    missing = [c.name for c in sc.criteria if c.name not in sc.bounds]
    assert missing == ["c"]
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenarios_registry.py -q`
Expected: FAIL, no existe el paquete.

- [ ] **Step 3: Write minimal implementation**

`scenarios/base.py`:

```python
# SPDX-License-Identifier: GPL-3.0
"""What every scenario looks like.

A scenario builds its cues on the bridge, fires, waits out its audio and stops.
It never launches or closes OBS, and it never creates or destroys a bus: the tap
is created with the bus and the derivation file is named after the bus and opened
with "wb", so a bus recreated under the same name truncates the file and takes
every earlier scenario's stretch with it.
"""
from dataclasses import dataclass, field
from typing import Callable, List


@dataclass(frozen=True)
class Criterion:
    name: str
    reader: Callable          # (slice_path, log_window_text, scenario) -> number or None
    bus: str                  # which bus's derivation this is read from


@dataclass
class Scenario:
    name: str
    criteria: List[Criterion]
    bounds: dict
    own_process: bool = False
    buses: List[str] = field(default_factory=lambda: ["main"])

    def material(self):
        """Files this scenario needs. Returns a dict of role -> path."""
        raise NotImplementedError

    def build(self, panel):
        """Create the cues and return the id to fire."""
        raise NotImplementedError

    def duration(self):
        """Seconds of audio that have to sound."""
        raise NotImplementedError

    def teardown(self, panel):
        """Remove the cues this scenario created. Never a bus."""
        raise NotImplementedError
```

`scenarios/__init__.py` arranca con la lista vacía salvo el primero, que llega en la tarea 10; hasta
entonces el test de registro se salta con `pytest.mark.skipif` sobre `ORDER` vacío. Para no dejar el
test colgando, esta tarea deja `ORDER = []` y `select`:

```python
# SPDX-License-Identifier: GPL-3.0
"""The batch, in the order it runs.

An explicit list, not a scan of the directory: the order matters -- the buffer
scenario runs first and in its own process -- and an order that depends on how
the filesystem lists a directory is an order that changes by itself.
"""
import sys

ORDER = []


def select(only):
    if only is None:
        return list(ORDER)
    picked = [s for s in ORDER if s.name == only]
    if not picked:
        names = ", ".join(s.name for s in ORDER) or "(ninguno)"
        raise SystemExit(f"no scenario named {only!r}; there are: {names}")
    return picked
```

Los tests que recorren `ORDER` pasan vacíos y se vuelven exigentes en cuanto entren escenarios; el
de `select` con nombre desconocido y el de `select(None)` valen desde ya.

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_scenarios_registry.py -q`
Expected: PASS, 4 casos.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios tools/audio_bench/test_scenarios_registry.py
git commit -m "feat(bench): the scenario contract and its explicit order"
```

---

### Task 10: El corredor

**Files:**
- Create: `tools/audio_bench/run_suite.py`
- Test: `tools/audio_bench/test_run_suite.py`

**Interfaces:**
- Consumes: `obs_session.launch/close`, `scenarios.select`, `derivation_slice.frames_now/slice_from`, `log_window.slice_log`, `bounds.judge`, `report.*`.
- Produces: `dll_is_current(dll_path: str, source_dirs: list) -> bool`; `stamp(t: float) -> str` (reloj de pared a `"HH:MM:SS.mmm"`); `run_batch(scenarios, panel, derive_base, log_path, artifacts) -> rows`; `obs_version(log_text: str) -> str`.

- [ ] **Step 1: Write the failing test**

```python
import os
import time

import pytest

from run_suite import bus_paths, dll_is_current, obs_version, stamp


def test_a_dll_newer_than_every_source_is_current(tmp_path):
    src = tmp_path / "src"
    src.mkdir()
    (src / "a.cpp").write_text("x")
    dll = tmp_path / "spectra-obs.dll"
    dll.write_text("y")
    os.utime(dll, (time.time() + 10, time.time() + 10))
    assert dll_is_current(str(dll), [str(src)])


def test_a_dll_older_than_a_source_is_not(tmp_path):
    # A stale binary lies with exactly the confidence of a fresh one. In s121
    # it cost three rounds of measuring.
    src = tmp_path / "src"
    src.mkdir()
    dll = tmp_path / "spectra-obs.dll"
    dll.write_text("y")
    later = time.time() + 10
    (src / "a.cpp").write_text("x")
    os.utime(src / "a.cpp", (later, later))
    assert not dll_is_current(str(dll), [str(src)])


def test_a_missing_dll_is_not_current(tmp_path):
    assert not dll_is_current(str(tmp_path / "nope.dll"), [str(tmp_path)])


def test_only_source_files_count(tmp_path):
    # A touched .md or a build artefact must not fail the check: it would train
    # everyone to ignore it.
    src = tmp_path / "src"
    src.mkdir()
    dll = tmp_path / "spectra-obs.dll"
    dll.write_text("y")
    later = time.time() + 10
    (src / "notes.md").write_text("x")
    os.utime(src / "notes.md", (later, later))
    assert dll_is_current(str(dll), [str(src)])


def test_a_stamp_has_millisecond_resolution():
    s = stamp(0.0)
    assert len(s) == len("00:00:00.000")
    assert s[2] == ":" and s[8] == "."


def test_the_obs_version_is_read_off_the_log_rather_than_assumed():
    # The exact line OBS writes, from the log of 2026-08-20 07:00:24. Reading
    # it matters more than it looks: state.md recorded 32.2.1 and that machine
    # was already running 32.2.2, and two batches on different builds are not
    # the same measurement.
    log = ("07:00:24.330: Windows Version: 10.0 Build 19045\n"
           "07:00:24.903: OBS 32.2.2 (64-bit, windows)\n")
    assert obs_version(log) == "32.2.2"


def test_an_unknown_version_says_so_rather_than_guessing():
    assert obs_version("07:00:24.330: nothing useful here\n") == "unknown"


def test_a_bus_id_maps_to_the_file_its_source_name_produces():
    # The gap this closes: reading the derivation of the bus called "main"
    # means opening "<base>-Spectra Bus_ Main.wav". Building the path from the
    # id opens nothing, and every criterion comes back unmeasured.
    snap = {"buses": [{"id": "main", "name": "Main"}, {"id": "fx", "name": "FX"}]}
    got = bus_paths(snap, "d")
    assert got["main"] == "d-Spectra Bus_ Main.wav"
    assert got["fx"] == "d-Spectra Bus_ FX.wav"


def test_a_snapshot_with_no_buses_maps_nothing_rather_than_guessing():
    assert bus_paths({}, "d") == {}
```

Añadir `bus_paths` y `obs_version` al import del test.

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_run_suite.py -q`
Expected: FAIL, no existe `run_suite`.

- [ ] **Step 3: Write minimal implementation**

```python
# SPDX-License-Identifier: GPL-3.0
"""One batch: one OBS process, several scenarios inside, one report.

The runner is the only piece that knows about processes and about buses. It
creates every bus any scenario will need, once, at session start, and destroys
none of them: the tap is created with the bus and named after it, so a recreated
bus truncates the derivation.

Nothing is deleted when a batch fails. The derivation is the only evidence of
what happened, and a bench that tidies away the proof of a failure nobody has
looked at yet is worse than one that leaves clutter.

Every path here is absolute, built off ROOT. A take once ran with a broken cue
and a silent bus because a material path was relative to somewhere else (s121).

Usage, from anywhere -- the script's own directory is what puts the analyzers and
the scenarios on the path, not the working directory:
  python tools/audio_bench/run_suite.py
  python tools/audio_bench/run_suite.py --only loop
  python tools/audio_bench/run_suite.py --compare a.json b.json
"""
import argparse
import json
import os
import platform
import re
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), "debug"))

# Panel only, deliberately: probe_cue_clicks also exports Obs, which opens
# obs-websocket on 4455 with no authentication. The suite drives everything it
# needs through the panel, and pulling in that dependency for nothing would put
# an unauthenticated socket in the path of every batch.
from probe_cue_clicks import Panel, aside_autosave  # noqa: E402

from bounds import judge  # noqa: E402
from derivation_slice import derivation_path, frames_now, slice_from  # noqa: E402
from log_window import slice_log  # noqa: E402
from obs_session import LOGDIR, close, launch  # noqa: E402
from report import compare, exit_code, render_text, to_json  # noqa: E402
from scenarios import select  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHOW = os.path.join(ROOT, "examples", "shows", "01-tour.spectra")
# The DEPLOYED dll, not the build output: OBS loads this one, and a build that
# was never copied over is exactly the case this check exists to catch.
DLL = os.path.join(os.environ.get("ProgramData", r"C:\ProgramData"), "obs-studio",
                   "plugins", "spectra-obs", "bin", "64bit", "spectra-obs.dll")
SOURCE_DIRS = [os.path.join(ROOT, "host", "src"),
               os.path.join(ROOT, "host", "include"),
               os.path.join(ROOT, "core", "src"),
               os.path.join(ROOT, "core", "include")]
SOURCE_EXT = (".cpp", ".h", ".hpp")
SETTLE_S = 2.0
TAIL_S = 3.0


_OBS_VERSION = re.compile(r"^\d{2}:\d{2}:\d{2}\.\d{3}: OBS ([\d.]+) \(", re.M)


def stamp(t):
    return time.strftime("%H:%M:%S", time.localtime(t)) + f".{int(t % 1 * 1000):03d}"


def obs_version(log_text):
    """Which OBS wrote this log, for the report header.

    Read rather than assumed: the build under this machine moved from 32.2.1 to
    32.2.2 without anything in the project noticing, and two batches on
    different builds are not the same measurement.
    """
    m = _OBS_VERSION.search(log_text)
    return m.group(1) if m else "unknown"


def dll_is_current(dll_path, source_dirs):
    """Whether the deployed binary is newer than every source it is built from.

    Only source extensions count. Failing on a touched .md would train everyone
    to ignore the check, and a check nobody reads is worse than no check.
    """
    if not os.path.exists(dll_path):
        return False
    dll_mtime = os.path.getmtime(dll_path)
    for root in source_dirs:
        for dirpath, _, files in os.walk(root):
            for f in files:
                if f.endswith(SOURCE_EXT):
                    if os.path.getmtime(os.path.join(dirpath, f)) > dll_mtime:
                        return False
    return True
```

Y el cuerpo de la tanda, en el mismo archivo:

```python
def bus_paths(snapshot, derive_base):
    """Bus id -> the derivation file the tap writes for it.

    Two different fields: the show and the snapshot speak ids ("main"), and the
    tap names its file after the SOURCE name ("Spectra Bus: Main"). Resolved off
    the snapshot rather than assumed, so a renamed bus moves the path with it.
    """
    return {b["id"]: derivation_path(derive_base, "Spectra Bus: " + b["name"])
            for b in snapshot.get("buses", [])}


def run_batch(scenarios, panel, derive_base, log_path, artifacts):
    """Every scenario in one session. Returns the report rows."""
    rows = []
    paths = bus_paths(panel.snap(), derive_base)
    for sc in scenarios:
        missing = [b for b in sc.buses if b not in paths]
        if missing:
            print(f"[{sc.name}] no medido: sin bus {missing}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
        origins = {bus: frames_now(paths[bus]) for bus in sc.buses}
        t0 = stamp(time.time())
        fired = None
        try:
            fired = sc.build(panel)
            # A scenario may deliberately fire nothing: the buffer one measures
            # what opening the show and building the buses already cost.
            if fired is not None:
                panel.cmd({"cmd": "play_cue", "cue_id": fired})
            time.sleep(sc.duration() + TAIL_S)
            if fired is not None:
                panel.cmd({"cmd": "panic"})
        except Exception as ex:
            print(f"[{sc.name}] no medido: {ex}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
        finally:
            t1 = stamp(time.time())
            try:
                sc.teardown(panel)
            except Exception as ex:
                print(f"[{sc.name}] teardown incompleto: {ex}", file=sys.stderr)
            time.sleep(SETTLE_S)
        whole = open(log_path, errors="ignore").read()
        # A scenario in its own process owns its whole log. The buffer one needs
        # that: what it measures happens while the show opens and the buses are
        # built, which is BEFORE its own window starts, so windowing it would
        # read zero off a session that buffered 149 ms.
        text = whole if sc.own_process else slice_log(whole, t0, t1)
        for c in sc.criteria:
            cut = slice_from(paths[c.bus], origins[c.bus],
                             os.path.join(artifacts, f"{sc.name}-{c.bus}.wav"))
            try:
                measured = c.reader(cut, text, sc)
            except Exception as ex:
                print(f"[{sc.name}/{c.name}] no medido: {ex}", file=sys.stderr)
                measured = None
            rows.append((sc.name, c.name, judge(measured, sc.bounds[c.name])))
    return rows


def _unmeasured(sc):
    return [(sc.name, c.name, judge(None, sc.bounds[c.name])) for c in sc.criteria]
```

Y el `main`, en este orden:

1. `dll_is_current(DLL, SOURCE_DIRS)`. Si es falso, **abortar**: medir un binario viejo es peor que
   no medir. El resultado va a la cabecera aunque sea verde.
2. `aside_autosave()`, para que la tanda no escriba sobre el show. Deja archivos junto al show; se
   borran al terminar en verde y se dejan al fallar.
3. Crear el directorio de artefactos de la tanda bajo `%TEMP%`, con la fecha en el nombre.
4. Correr los escenarios con `own_process` **cada uno en su propio `launch`/`close`**, antes de la
   sesión compartida. Cada uno de esos procesos hace lo mismo que la sesión compartida antes de
   medir: abrir el show y crear los buses. Sin eso el escenario del búfer no mediría nada —
   **lo que mide es precisamente lo que cuesta construirlos**.
5. Un `launch` para el resto: abrir el show, crear con `add_bus` los buses de `buses_needed` que el
   show no traiga ya, y llamar a `run_batch`.
6. Leer `obs_version` del log, montar la cabecera —versión, fecha del dll, `platform.node()` como
   máquina, segundos de la tanda y si el dll estaba al día—, escribir el texto por pantalla y el
   JSON al directorio de la tanda.
7. Si `exit_code(rows)` es 0, borrar las derivaciones y los recortes, dejando el informe. **Si no
   lo es, no borrar nada**: son la única prueba de qué pasó.
8. Salir con `exit_code(rows)`.

`--compare a.json b.json` no arranca nada: carga los dos, imprime `compare` y sale 0.

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_run_suite.py -q`
Expected: PASS, 9 casos.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/run_suite.py tools/audio_bench/test_run_suite.py
git commit -m "feat(bench): the batch runner"
```

---

### Task 11: Escenario 1, el búfer

**Files:**
- Create: `tools/audio_bench/scenarios/buffer.py`
- Modify: `tools/audio_bench/scenarios/__init__.py`
- Test: `tools/audio_bench/test_scenario_buffer.py`

**Interfaces:**
- Produces: `BufferScenario`, con `own_process = True`, `criteria` = C5 y crecimiento del búfer al construir los buses.
- Produces: `buffering_ms(log_text: str) -> int`, milisegundos totales que las líneas de la ventana declaran.

- [ ] **Step 1: Write the failing test**

```python
from scenarios.buffer import buffering_ms


def test_no_buffering_line_is_zero_milliseconds():
    assert buffering_ms("07:00:24.000: CPU Name: whatever\n") == 0


def test_the_milliseconds_of_each_line_are_added_up():
    # s121 measured 21 ms on the monitor bus and 128 ms on the FX bus, both
    # before any cue fired. The count of events was never the quantity that
    # mattered; the milliseconds are.
    log = ("07:00:26.982: adding 21 milliseconds of audio buffering, total audio "
           "buffering is now 21 milliseconds (source: Spectra Bus: Monitor)\n"
           "07:00:29.157: adding 128 milliseconds of audio buffering, total audio "
           "buffering is now 149 milliseconds (source: Spectra Bus: FX)\n")
    assert buffering_ms(log) == 149


def test_a_restart_line_adds_nothing():
    assert buffering_ms("07:00:31.000: Restarting source audio\n") == 0
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenario_buffer.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

```python
# SPDX-License-Identifier: GPL-3.0
"""What the buses alone cost the global audio buffer of OBS.

Its own process, and first in the batch: the global buffer is monotonic --
total_buffering_ticks is never reset anywhere in libobs -- so a session that
already played cannot say anything about buffering.

This scenario fires nothing. Everything it measures happens while the show opens
and the buses are built, which is where s121 found 21 ms on one bus and 128 ms
on another.
"""
import re

from bounds import Bound
from scenarios.base import Criterion, Scenario

_ADDING = re.compile(r"adding (\d+) milliseconds of audio buffering")


def buffering_ms(log_text):
    return sum(int(m) for m in _ADDING.findall(log_text))


class BufferScenario(Scenario):
    def __init__(self):
        super().__init__(
            name="buffer",
            own_process=True,
            buses=["main"],
            criteria=[Criterion("C5 buffering ms",
                                lambda cut, text, sc: buffering_ms(text), "main")],
            bounds={"C5 buffering ms": Bound(limit=None, direction="max",
                                             origin="[PENDIENTE]")})

    def material(self):
        return {}

    def build(self, panel):
        return None      # fires nothing

    def duration(self):
        return 0.0

    def teardown(self, panel):
        pass
```

El corredor trata `build` devolviendo `None` como "no dispares nada": salta el `play_cue` y el
`panic`, y mide la ventana igual.

- [ ] **Step 4: Register it**

En `scenarios/__init__.py`:

```python
from scenarios.buffer import BufferScenario

ORDER = [BufferScenario()]
```

- [ ] **Step 5: Now that the registry has an entry, make it walk it**

Añadir a `tools/audio_bench/test_scenarios_registry.py` las comprobaciones que la tarea 9 no podía
tener. Estas son las que protegen a todos los escenarios que vengan después.

```python
def test_the_order_starts_with_the_buffer_one_in_its_own_process():
    # The buffer criterion dies as soon as the session plays anything: the
    # global audio buffer of OBS is monotonic.
    assert ORDER[0].name == "buffer"
    assert ORDER[0].own_process is True


def test_no_other_scenario_asks_for_its_own_process():
    # Every extra process is a full OBS launch, which is the cost this batch
    # exists to stop paying seven times over.
    assert [s.name for s in ORDER if s.own_process] == ["buffer"]


def test_every_scenario_has_a_bound_for_each_criterion_it_declares():
    for s in ORDER:
        for c in s.criteria:
            assert c.name in s.bounds, f"{s.name} declares {c.name} with no bound"


def test_every_criterion_names_a_bus_the_scenario_declared():
    for s in ORDER:
        for c in s.criteria:
            assert c.bus in s.buses, f"{s.name}/{c.name} reads from a bus it did not declare"


def test_names_are_unique():
    names = [s.name for s in ORDER]
    assert len(names) == len(set(names))


def test_only_picks_one_scenario():
    assert [s.name for s in select("buffer")] == ["buffer"]
```

- [ ] **Step 6: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS, con el registro ya no vacío y sus comprobaciones activas.

- [ ] **Step 7: Commit**

```bash
git add tools/audio_bench/scenarios/buffer.py tools/audio_bench/scenarios/__init__.py tools/audio_bench/test_scenario_buffer.py tools/audio_bench/test_scenarios_registry.py
git commit -m "feat(bench): the buffer scenario, in a process of its own"
```

---

### Task 12: Escenario 2, el bucle simple

Reusa los lectores que ya existen: `derived_marks`, `expected_loop`, `seam_transients`,
`compare_derived`, y las cuentas de log de `read_criteria`.

**Files:**
- Create: `tools/audio_bench/scenarios/loop.py`
- Modify: `tools/audio_bench/scenarios/__init__.py`
- Test: `tools/audio_bench/test_scenario_loop.py`

**Interfaces:**
- Produces: `LoopScenario(loops=5)`, criterios C1, C2, C3, C6, secos y holgura, todos sobre `main`.

- [ ] **Step 1: Write the failing test**

Contra una respuesta conocida: una derivación sintética construida a mano con un periodo que sabemos.

```python
import array
import wave

from make_material import LOOP_END_MS, LOOP_START_MS, make_material
from scenarios.loop import LoopScenario, period_ms

RATE = 48000


def test_the_period_of_a_concatenation_we_built_is_the_one_we_asked_for(tmp_path):
    # The instrument is judged against a take whose answer is known by
    # construction, never against its own output: locate_mix passed its tests
    # and answered backwards (s121).
    src = tmp_path / "m.wav"
    make_material(str(src), RATE, "wav")
    from expected_loop import expected_concat
    samples = expected_concat(str(src), LOOP_START_MS, LOOP_END_MS, 3)
    derived = tmp_path / "d.wav"
    with wave.open(str(derived), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())
    got = period_ms(str(derived), str(src))
    assert got == [2000.0, 2000.0]


def test_the_scenario_declares_a_bound_for_every_criterion_it_reads():
    sc = LoopScenario(loops=5)
    for c in sc.criteria:
        assert c.name in sc.bounds


def test_the_duration_follows_the_number_of_turns():
    assert LoopScenario(loops=5).duration() < LoopScenario(loops=20).duration()
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenario_loop.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

`period_ms(derived, source)` envuelve lo que `read_criteria` ya hace: localizar el origen con
`derivation_origin.locate`, recortar, leer las marcas con `derived_marks.mark_runs` y devolver los
periodos entre cabeceras consecutivas. `LoopScenario.build` crea una cue de audio sobre el material
marcado con `loop_count = loops`, ganancia unidad, y la devuelve; `teardown` la borra con
`remove_cue`. `duration()` devuelve `LOOP_END_MS/1000 + loops * 2.0`.

Umbrales, copiados de la décima tanda con su origen:

```python
BOUNDS = {
    "C1 marks intact": Bound(limit=None, direction="exact", origin="[PENDIENTE]"),
    "C2 period ms": Bound(limit=2000.5, direction="max", origin="s120, novena tanda, box-a"),
    "C3 seam peak": Bound(limit=None, direction="max", origin="[PENDIENTE]"),
    "C6 exact": Bound(limit=0, direction="exact", origin="s120, novena tanda, box-a"),
    "dry blocks": Bound(limit=0, direction="exact", origin="s120, novena tanda, box-a"),
    "prefetch slack ms": Bound(limit=None, direction="min", origin="[PENDIENTE]"),
}
```

Los `[PENDIENTE]` se rellenan en la tarea 19 con la primera tanda real. Un umbral inventado sería
peor que ninguno.

- [ ] **Step 4: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios/loop.py tools/audio_bench/scenarios/__init__.py tools/audio_bench/test_scenario_loop.py
git commit -m "feat(bench): the simple loop scenario"
```

---

### Task 13: Escenario 3, la mezcla de N cues

**Files:**
- Create: `tools/audio_bench/scenarios/mix.py`
- Modify: `tools/audio_bench/scenarios/__init__.py`
- Test: `tools/audio_bench/test_scenario_mix.py`

**Interfaces:**
- Produces: `MixScenario(members=3)`, criterios C7, deriva entre miembros y alineación de arranque, sobre `main`.

- [ ] **Step 1: Write the failing test**

```python
import array
import wave

from make_material import make_member
from scenarios.mix import MixScenario, start_offsets

RATE = 48000
HZ = [400, 600, 1000]
OFFSETS = [0, 2048, 3072]


def test_offsets_of_a_take_we_built_come_back_as_we_built_them(tmp_path):
    # Built with known displacements, which is the only way this reads as a
    # measurement: in s120 locate_mix answered [0, -3072, -3072] with mismatch
    # 0 on a take built as [0, 2048, 3072], because a pure tone fits any shift
    # of whole periods exactly.
    members = []
    for i, hz in enumerate(HZ):
        p = tmp_path / f"m{i}.wav"
        make_member(str(p), RATE, hz, 0.3, 4000)
        members.append(str(p))

    total = 4000 * RATE // 1000 + max(OFFSETS)
    mixed = [0] * total
    for path, off in zip(members, OFFSETS):
        with wave.open(path) as w:
            a = array.array("h")
            a.frombytes(w.readframes(w.getnframes()))
        for i, v in enumerate(a):
            mixed[off + i] += v

    derived = tmp_path / "d.wav"
    with wave.open(str(derived), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", mixed).tobytes())

    assert start_offsets(str(derived), members) == OFFSETS


def test_every_child_starting_in_the_same_pass_lands_on_the_same_block():
    # What s121 fixed: a voice became audible at the end of its own preparation,
    # and the children were launched in series. The product answered [0, 0, 0]
    # once the voices were published as a batch.
    sc = MixScenario(members=3)
    assert sc.bounds["start alignment samples"].limit == 0


def test_the_scenario_reads_from_one_bus():
    assert {c.bus for c in MixScenario(members=3).criteria} == {"main"}
```

Rellenar el `...` con la construcción del wav sintético, igual que en la tarea 12: material por
miembro con `make_member`, sumado con los desplazamientos dados, escrito a wav.

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenario_mix.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

`build` crea un grupo timeline con `members` hijos, cada uno con su material y su región, copiando
la forma de `build_mix` en `take_loop_region.py:195-230`; los `pre_wait_ms` a 0, que es lo que hace
que arranquen en la misma pasada. `start_offsets` envuelve `derivation_origin.locate_mix` y devuelve
los arranques relativos. `teardown` borra el grupo, que se lleva a los hijos.

- [ ] **Step 4: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios/mix.py tools/audio_bench/scenarios/__init__.py tools/audio_bench/test_scenario_mix.py
git commit -m "feat(bench): the N-cue mix scenario"
```

---

### Task 14: Lectura nueva — la envolvente aplicada

**Files:**
- Create: `tools/audio_bench/envelope_shape.py`
- Test: `tools/audio_bench/test_envelope_shape.py`

**Interfaces:**
- Produces: `envelope_error(derived_path: str, source_path: str, points: list, rate: int) -> float`, el peor error relativo entre la ganancia observada y la programada, leído por ventanas.

- [ ] **Step 1: Write the failing test**

```python
import array
import math
import wave

import pytest

from envelope_shape import envelope_error

RATE = 48000


def _tone(n, hz=480, amp=1.0):
    return [int(amp * 20000 * math.sin(2 * math.pi * hz * i / RATE)) for i in range(n)]


def _write(path, samples):
    with wave.open(str(path), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())


def test_a_flat_signal_against_a_flat_envelope_has_no_error(tmp_path):
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    _write(src, _tone(RATE))
    _write(der, _tone(RATE))
    assert envelope_error(str(der), str(src), [[0, 1.0], [1000, 1.0]], RATE) < 0.02


def test_a_signal_at_half_gain_against_a_flat_envelope_shows_it(tmp_path):
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    _write(src, _tone(RATE))
    _write(der, _tone(RATE, amp=0.5))
    assert envelope_error(str(der), str(src), [[0, 1.0], [1000, 1.0]], RATE) > 0.4


def test_a_ramp_the_signal_follows_reads_as_no_error(tmp_path):
    # Built so the answer is known: the derived file IS the source times the
    # ramp, sample by sample.
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    base = _tone(RATE)
    _write(src, base)
    _write(der, [int(v * (i / RATE)) for i, v in enumerate(base)])
    assert envelope_error(str(der), str(src), [[0, 0.0], [1000, 1.0]], RATE) < 0.05


def test_a_ramp_the_signal_runs_backwards_on_is_caught(tmp_path):
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    base = _tone(RATE)
    _write(src, base)
    _write(der, [int(v * (1 - i / RATE)) for i, v in enumerate(base)])
    assert envelope_error(str(der), str(src), [[0, 0.0], [1000, 1.0]], RATE) > 0.5
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_envelope_shape.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

Ventanas de 10 ms; en cada una, la razón entre el RMS de lo derivado y el RMS de la fuente es la
ganancia observada; se compara con la interpolación lineal de `points` en el centro de la ventana;
se descartan las ventanas donde el RMS de la fuente es despreciable, porque una razón contra
silencio no es una ganancia. Devuelve el peor error absoluto.

- [ ] **Step 4: Run test to verify it passes**

Run: `python -m pytest tools/audio_bench/test_envelope_shape.py -q`
Expected: PASS, 4 casos.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/envelope_shape.py tools/audio_bench/test_envelope_shape.py
git commit -m "feat(bench): reading the gain envelope that was actually applied"
```

---

### Task 15: Escenario 4, envolventes y transporte

**Files:**
- Create: `tools/audio_bench/scenarios/envelopes.py`
- Modify: `tools/audio_bench/scenarios/__init__.py`
- Test: `tools/audio_bench/test_scenario_envelopes.py`

**Interfaces:**
- Produces: `EnvelopeScenario`, criterios "envelope error" (con `envelope_shape`) y "seek position error", sobre `main`. **Sin C6 ni C7**: la ganancia no es unitaria por definición.

- [ ] **Step 1: Write the failing test**

```python
import pytest

from scenarios.envelopes import EnvelopeScenario
from take_guards import blocks_exactness


def test_the_scenario_declares_no_exactness_criterion():
    # Fades move every sample, so a sample-for-sample comparison against the
    # file fails on scale rather than on position. The take is valid; C6 and C7
    # are not readable off it.
    names = {c.name for c in EnvelopeScenario().criteria}
    assert not any(n.startswith("C6") or n.startswith("C7") for n in names)


def test_its_own_cue_params_would_block_exactness():
    # Consistency between what the scenario declares and what it builds: if the
    # guard says these params are fine, the scenario is not testing a fade.
    assert blocks_exactness(EnvelopeScenario().cue_params()) != []


def test_every_criterion_has_a_bound():
    sc = EnvelopeScenario()
    for c in sc.criteria:
        assert c.name in sc.bounds
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenario_envelopes.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

`cue_params()` devuelve los parámetros de la cue con la lane de `volume` que el escenario programa,
y `build` los usa, para que el test de arriba compare lo declarado contra lo construido. La parte de
transporte hace `pause_cue`, `seek_cue` y `resume_cue` a tiempos fijos dentro de `duration()`, y el
lector de "seek position error" localiza la marca tras el seek y la compara con la posición pedida.
Ambos umbrales nacen `[PENDIENTE]`.

- [ ] **Step 4: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios/envelopes.py tools/audio_bench/scenarios/__init__.py tools/audio_bench/test_scenario_envelopes.py
git commit -m "feat(bench): the envelopes and transport scenario"
```

---

### Task 16: Escenario 5, encaminamiento

**Files:**
- Create: `tools/audio_bench/scenarios/routing.py`
- Modify: `tools/audio_bench/scenarios/__init__.py`, `tools/audio_bench/run_suite.py`
- Test: `tools/audio_bench/test_scenario_routing.py`

**Interfaces:**
- Produces: `RoutingScenario`, con `buses = ["main", "fx"]` y criterios que leen de los dos.
- El corredor crea el bus `fx` al abrir la sesión con `add_bus`, junto a `main`.

- [ ] **Step 1: Write the failing test**

```python
import pytest

from scenarios.routing import RoutingScenario


def test_the_scenario_reads_from_two_buses():
    assert {c.bus for c in RoutingScenario().criteria} == {"main", "fx"}


def test_every_bus_it_reads_from_is_one_it_declared():
    sc = RoutingScenario()
    for c in sc.criteria:
        assert c.bus in sc.buses


def test_it_declares_no_exactness_criterion():
    names = {c.name for c in RoutingScenario().criteria}
    assert not any(n.startswith("C6") or n.startswith("C7") for n in names)


def test_the_runner_creates_every_bus_any_scenario_declares():
    # The buses belong to the session: a scenario that created its own would
    # reopen the derivation file with "wb" and truncate every earlier
    # scenario's stretch.
    from run_suite import buses_needed
    from scenarios import ORDER
    assert "fx" in buses_needed(ORDER)
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenario_routing.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

`buses_needed(scenarios)` en `run_suite.py` devuelve la unión ordenada de los `buses` de todos los
escenarios; el `main` los crea con `add_bus` al abrir la sesión, saltando los que el show ya trae.
`RoutingScenario.build` crea una cue con dos sends, uno a cada bus, con trims distintos, y fija
volumen y balance de bus con `edit_bus`. Los criterios comparan lo que llegó a cada derivación
contra lo que sus sends dicen. Umbrales `[PENDIENTE]`.

- [ ] **Step 4: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios/routing.py tools/audio_bench/scenarios/__init__.py tools/audio_bench/run_suite.py tools/audio_bench/test_scenario_routing.py
git commit -m "feat(bench): the routing scenario, over two buses"
```

---

### Task 17: Escenario 6, sincronismo con vídeo

Es el que cubre el hueco que la tarea 1 arregló. Sin él, nada impide que vuelva.

**Files:**
- Create: `tools/audio_bench/scenarios/video_sync.py`
- Modify: `tools/audio_bench/scenarios/__init__.py`
- Test: `tools/audio_bench/test_scenario_video_sync.py`

**Interfaces:**
- Produces: `VideoSyncScenario`, criterios "video audio offset ms" y "video pan applied", sobre `main`.
- Produces: `channel_balance(derived_path: str) -> float`, en -1..+1, leído del RMS de cada canal.

- [ ] **Step 1: Write the failing test**

```python
import array
import math
import wave

import pytest

from scenarios.video_sync import channel_balance

RATE = 48000


def _write_stereo(path, left, right):
    inter = []
    for l, r in zip(left, right):
        inter += [l, r]
    with wave.open(str(path), "w") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", inter).tobytes())


def _tone(n, amp=1.0):
    return [int(amp * 20000 * math.sin(2 * math.pi * 480 * i / RATE)) for i in range(n)]


def test_equal_channels_read_as_centred(tmp_path):
    p = tmp_path / "d.wav"
    _write_stereo(p, _tone(RATE), _tone(RATE))
    assert channel_balance(str(p)) == pytest.approx(0.0, abs=0.02)


def test_a_silent_right_channel_reads_as_full_left(tmp_path):
    p = tmp_path / "d.wav"
    _write_stereo(p, _tone(RATE), [0] * RATE)
    assert channel_balance(str(p)) == pytest.approx(-1.0, abs=0.02)


def test_a_silent_left_channel_reads_as_full_right(tmp_path):
    p = tmp_path / "d.wav"
    _write_stereo(p, [0] * RATE, _tone(RATE))
    assert channel_balance(str(p)) == pytest.approx(1.0, abs=0.02)


def test_a_half_attenuated_right_channel_lands_between(tmp_path):
    p = tmp_path / "d.wav"
    _write_stereo(p, _tone(RATE), _tone(RATE, amp=0.5))
    got = channel_balance(str(p))
    assert -0.5 < got < -0.2


def test_the_scenario_asks_for_a_pan_that_is_not_centred():
    # The defect this scenario exists for: with the new chain, a video cue's pan
    # was applied to nothing. A centred pan would pass either way.
    from scenarios.video_sync import VideoSyncScenario
    assert VideoSyncScenario().pan != 0.0
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenario_video_sync.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

`channel_balance` lee el wav estéreo, saca el RMS de cada canal y devuelve `(r - l) / (r + l)`, con
0 si los dos son despreciables. `VideoSyncScenario.build` crea una cue de vídeo con material que
lleva audio y envolvente de pan fija distinta de 0, y una cue de audio disparada a la vez; el
criterio de desfase compara los arranques de las dos en la derivación, y el de pan compara
`channel_balance` con el pan pedido.

La derivación es mono (`derivation_tap.h`), así que **el criterio del pan no se lee de ella**: se lee
de una segunda toma con el bus configurado a un solo lado, o del propio bus estéreo si se añade un
tap estéreo. Decidirlo al implementar y **dejar el criterio como no medido antes que inventar una
lectura**: un pan certificado por un instrumento mono sería exactamente el tipo de medida que este
proyecto ya se ha comido una vez.

- [ ] **Step 4: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios/video_sync.py tools/audio_bench/scenarios/__init__.py tools/audio_bench/test_scenario_video_sync.py
git commit -m "feat(bench): the video sync scenario"
```

---

### Task 18: Escenario 7, la pasada de carga

**Files:**
- Create: `tools/audio_bench/scenarios/load.py`
- Modify: `tools/audio_bench/scenarios/__init__.py`
- Test: `tools/audio_bench/test_scenario_load.py`

**Interfaces:**
- Produces: `LoadScenario(cues=8)`, criterios secos, holgura de prefetch, reinicios y pico de bus. **Sin exactitud**: bajo carga se pregunta si el motor aguanta, no si la muestra cuadra.

- [ ] **Step 1: Write the failing test**

```python
from scenarios.load import LoadScenario


def test_it_measures_survival_rather_than_exactness():
    names = {c.name for c in LoadScenario().criteria}
    assert names == {"dry blocks", "prefetch slack ms", "restarts", "bus peak"}


def test_more_cues_do_not_change_how_long_it_runs():
    # The load scenario varies the load, not the length: two batches whose load
    # passes ran for different times would not be comparable.
    assert LoadScenario(cues=4).duration() == LoadScenario(cues=16).duration()


def test_dry_blocks_are_judged_exactly_against_zero():
    assert LoadScenario().bounds["dry blocks"].direction == "exact"
```

- [ ] **Step 2: Run test to verify it fails**

Run: `python -m pytest tools/audio_bench/test_scenario_load.py -q`
Expected: FAIL.

- [ ] **Step 3: Write minimal implementation**

`build` crea `cues` cues de audio en un grupo timeline, todas sobre los buses de la sesión, con
material de longitudes distintas. Los lectores son los del log, ya escritos: los secos y los
reinicios se cuentan de la ventana; la holgura y el pico salen de las líneas que el plugin ya emite
(`prefetch slack`, `bus peak`), con las expresiones regulares que `read_criteria.py` ya tiene.

- [ ] **Step 4: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios/load.py tools/audio_bench/scenarios/__init__.py tools/audio_bench/test_scenario_load.py
git commit -m "feat(bench): the load pass"
```

---

### Task 19: La primera tanda real, y los umbrales que faltan

Hasta aquí no se ha medido nada: se ha construido el instrumento. Esta tarea lo usa.

**Files:**
- Modify: los `bounds` de cada escenario
- Modify: `docs/archive/poc-resultados.md` (undécima tanda)
- Modify: `docs/build-notes.md` (cómo se corre la suite)

- [ ] **Step 1: Deploy the current dll and confirm it is current**

Compilar, filtrar la salida por `": error"`, desplegar el dll y comprobar su fecha contra el último
C++ tocado. Si se restauró algún archivo por copia, reconstruir con `--clean-first`: un `Copy-Item`
deja marcas de tiempo que el build incremental no ve.

- [ ] **Step 2: Run the whole batch**

Run: `python tools/audio_bench/run_suite.py`
Con OBS cerrado antes de empezar. Mientras corre, **no compilar ni correr tests**: contaminaría la
toma, y en s113 costó repetirla.

- [ ] **Step 3: Record the elapsed time**

Es el número que el spec dejó `[PENDIENTE]` con la estimación de dos o tres minutos. Anotarlo tal
cual salga, sea cual sea.

- [ ] **Step 4: Fill in the pending bounds**

Cada `[PENDIENTE]` toma su valor de esta tanda, con **holgura explícita** sobre lo medido, y con
origen `"s<N>, undecima tanda, <maquina>"`. Un umbral clavado al valor medido convierte cualquier
variación en un fallo.

- [ ] **Step 5: Write the round up in the results doc**

Undécima tanda en `docs/archive/poc-resultados.md`: qué escenarios corrieron, qué dio cada criterio, cuánto
tardó la tanda, y qué quedó no medido y por qué.

- [ ] **Step 6: Document how to run it**

En `docs/build-notes.md`, junto a lo del banco: `python tools/audio_bench/run_suite.py`, `--only`, `--compare`, dónde
quedan los artefactos y qué significan los tres códigos de salida.

- [ ] **Step 7: Commit**

```bash
git add tools/audio_bench docs/archive/poc-resultados.md docs/build-notes.md
git commit -m "feat(bench): the first real batch, and the thresholds it measured"
```

---

### Task 20: Retirar la toma vieja

**Files:**
- Delete: `tools/audio_bench/take_loop_region.py`
- Modify: `docs/build-notes.md`

- [ ] **Step 1: Confirm the suite covers what the take did**

El bucle simple y la mezcla de N cues son los dos modos de `take_loop_region.py`. Si algún criterio
que aquella daba no lo da ningún escenario, **no se retira**: se añade el criterio primero.

- [ ] **Step 2: Archive rather than delete**

Mover a `.archive/` antes de quitarlo del árbol, con la fecha en el nombre.

- [ ] **Step 3: Run the tests**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS, sin los casos que solo servían a la toma.

- [ ] **Step 4: Commit**

Los archivos, uno a uno. Nunca `git add -A`: en este árbol conviven artefactos de tomas y
autosaves apartados, y un añadido a ciegas se los lleva.

```bash
git add .archive/take_loop_region-2026-XX-XX.py docs/build-notes.md
git rm tools/audio_bench/take_loop_region.py
git commit -m "refactor(bench): the suite absorbs the single take"
```

---

## Lo que este plan no hace

- **Las cues que no hacen ruido** (MIDI, OSC, HTTP, control). Necesitan un segundo instrumento, las
  marcas del registro de eventos, y mezclarlo aquí deja dos bancos a medio hacer.
- **La cara del usuario.** Aplazada hasta terminar la app. Cuando se retome, la decisión diferida del
  spec espera ahí: reescribir los análisis en JS o exponer las lecturas en C++ para que las llamen
  los dos.
- **Sacar de `poc/` lo que queda de C++.** No es dependencia de esto, y no se hace a mitad de una
  tanda de medición.

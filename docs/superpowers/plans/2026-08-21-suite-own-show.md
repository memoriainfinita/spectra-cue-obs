# Show propio de la suite — plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** que la suite de audio abra un show propio, generado por el banco, con los buses y las 19 cues declarados, de modo que ningún criterio dependa del editor de cues para poder medirse.

**Architecture:** un módulo nuevo (`suite_show.py`) ensambla el show recorriendo los escenarios que van a correr; cada escenario declara sus cues en `cues()` y el id que dispara en `fires()`. El corredor escribe el show en la carpeta de artefactos de la tanda, lo abre en las dos sesiones, y compara lo cargado con lo declarado antes de medir. `build()`, `teardown()` y `material()` desaparecen.

**Tech Stack:** Python 3 (banco y corredor), pytest, CDP contra el panel de OBS.

**Spec:** `docs/superpowers/specs/2026-08-21-suite-own-show-design.md`

## Global Constraints

- **El escenario no crea, edita ni borra nada.** `during()` queda solo para transporte: `play_cue`, `stop_cue`, `pause_cue`, `resume_cue`, `seek_cue`. Ningún `add_cue`, `edit_cues`, `remove_cue` ni `add_bus` en todo el banco cuando el plan termine.
- **Los buses son de la sesión** y nadie los destruye: el tap se crea con el bus y su archivo se abre con `"wb"`, así que recrear un bus trunca la derivación.
- **El show trae tres buses**, y el de monitorización se declara aunque ningún criterio lea su derivación: es lo que mide C5.
- **Las formas de `routing` se copian de `examples/shows/01-tour.spectra`**, no se deducen: `routing` es un blob opaco (`core/src/show_io.cpp:86`) que lee `BusManager::apply_routing` (`host/src/bus_manager.cpp:50-58`).
- **Ninguna cue declara `duration_ms`**: al cargar, `cue_from_json` lo convierte en `params.media_out_ms` y borra el original (`core/src/show_io.cpp:346-356`).
- **Un criterio que no se pudo medir sale "no medido", nunca pasado.**
- **Ningún umbral cambia de valor en este plan.** Si un número se mueve en la tanda de validación, se investiga; no se reajusta la cota para taparlo.
- Ninguna tanda se commitea como referencia. Los artefactos van a `%TEMP%`.
- Sin nombres de producto ajenos en los comentarios del código.
- Comando de test del banco: `python -m pytest tools/audio_bench -q` (193 casos al empezar este plan, según `state.md` s123).

---

### Task 1: El generador del show

El módulo que ensambla el show. No sabe de escenarios reales: recibe una lista de objetos con
`cues()` y devuelve el dict del show. Eso es lo que permite probarlo antes de que ningún escenario
declare nada.

**Files:**
- Create: `tools/audio_bench/suite_show.py`
- Test: `tools/audio_bench/test_suite_show.py`

**Interfaces:**
- Consumes: nada de tareas anteriores.
- Produces:
  - `BUSES` — lista de dicts de bus, en el orden en que van al show.
  - `LIST_ID` — `"suite-list"`.
  - `audio_cue(cue_id, name, target, params, pre_wait_ms=0) -> dict`
  - `video_cue(cue_id, name, target, params, pre_wait_ms=0) -> dict`
  - `group_cue(cue_id, name, children, mode="timeline") -> dict`
  - `build_show(scenarios) -> dict`
  - `write_show(scenarios, path) -> str` (devuelve `path`)

- [ ] **Step 1: Escribir los tests que fallan**

```python
# SPDX-License-Identifier: GPL-3.0
import json
import os

from suite_show import (BUSES, LIST_ID, audio_cue, build_show, group_cue,
                        video_cue, write_show)


class Stub:
    """Un escenario de mentira: lo que el generador necesita y nada mas."""

    def __init__(self, cues):
        self._cues = cues
        self.buses = ["main"]

    def cues(self):
        return self._cues


def test_the_show_carries_the_three_buses_in_the_shapes_the_host_reads():
    # routing is an opaque blob (show_io.cpp:86) read key by key by
    # BusManager::apply_routing (bus_manager.cpp:50-58): a mistyped key falls
    # back to the manager's default instead of failing.
    show = build_show([])
    by_id = {b["id"]: b for b in show["buses"]}
    assert list(by_id) == ["main", "fx", "monitor"]
    assert by_id["main"]["name"] == "Main"
    assert by_id["fx"]["name"] == "FX"
    assert by_id["monitor"]["routing"] == {"monitoring": "monitor_only",
                                           "tracks": 2}
    assert by_id["main"]["routing"] == {}
    assert by_id["fx"]["routing"] == {}


def test_the_main_bus_id_is_the_one_the_host_defaults_sends_to():
    # kMainBusId is "main" (show.h:15) and audio_params_from_cue sends every
    # bus-less send there (audio_params.cpp:29-36).
    assert BUSES[0]["id"] == "main"


def test_the_buses_are_left_at_unity():
    # The tap sits upstream of the bus source's volume, so the bus fader cannot
    # move any measured number; saying so is cheaper than measuring it.
    for b in BUSES:
        assert b["volume"] == 1.0
        assert b["balance"] == 0.0
        assert b["mute"] is False


def test_the_cues_come_from_the_scenarios_in_order():
    a = audio_cue("a", "first", "x.wav", {"volume": 1.0})
    b = audio_cue("b", "second", "y.wav", {"volume": 0.5})
    show = build_show([Stub([a]), Stub([b])])
    assert [c["id"] for c in show["lists"][0]["cues"]] == ["a", "b"]


def test_every_cue_is_numbered_so_none_of_them_lands_on_zero():
    # Without a "number", cue_from_json parses "0" for every cue
    # (show_io.cpp:324) and the whole show shares one number.
    child = audio_cue("kid", "kid", "x.wav", {})
    show = build_show([Stub([audio_cue("a", "a", "x.wav", {}),
                             group_cue("g", "g", [child])])])
    top = show["lists"][0]["cues"]
    assert [c["number"] for c in top] == ["1", "2"]
    assert top[1]["children"][0]["number"] == "2.1"


def test_the_active_list_is_the_one_the_show_carries():
    show = build_show([])
    assert show["active_list_id"] == LIST_ID
    assert show["lists"][0]["id"] == LIST_ID


def test_the_format_version_is_the_one_this_build_reads():
    assert build_show([])["format_version"] == 3


def test_a_group_declares_its_mode_and_its_children_carry_a_prewait():
    # pre_wait_ms is a cue field, not a param (show_io.cpp), and in a timeline
    # group it is the child's offset.
    child = audio_cue("kid", "kid", "x.wav", {}, pre_wait_ms=0)
    g = group_cue("g", "g", [child])
    assert g["type"] == "group"
    assert g["group_mode"] == "timeline"
    assert g["params"] == {}
    assert g["target"] == ""
    assert g["children"][0]["pre_wait_ms"] == 0


def test_a_video_cue_declares_its_type():
    assert video_cue("v", "v", "clip.mp4", {})["type"] == "video"


def test_no_cue_declares_duration_ms():
    # Loading moves it into params.media_out_ms and drops it
    # (show_io.cpp:346-356), so a declared duration_ms reads back as a
    # discrepancy that is not a defect.
    assert "duration_ms" not in audio_cue("a", "a", "x.wav", {})


def test_write_show_leaves_a_file_that_parses(tmp_path):
    path = str(tmp_path / "suite.spectra")
    assert write_show([Stub([audio_cue("a", "a", "x.wav", {})])], path) == path
    with open(path, encoding="utf-8") as f:
        assert json.load(f)["lists"][0]["cues"][0]["id"] == "a"
    assert os.path.splitext(path)[1] == ".spectra"
```

- [ ] **Step 2: Correr los tests y ver que fallan**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: FAIL con `ModuleNotFoundError: No module named 'suite_show'`

- [ ] **Step 3: Escribir el generador**

```python
# SPDX-License-Identifier: GPL-3.0
"""El show contra el que mide la suite, armado con los escenarios que corren.

Se genera por tanda en vez de commitearse: todo `target` es una ruta absoluta a
material bajo `poc/` -- que git ignora -- y a `host/data/video/clip.mp4`.

Los buses son una lista explicita y no `buses_needed()`. El de monitorizacion es
lo que mide el criterio del bufer: s121 leyo 21 ms en el y 128 en FX, y un show
que declarase solo los buses cuyas derivaciones se leen dejaria ese criterio
midiendo dos tercios de lo que mide hoy sin llegar a ponerse rojo, porque su
cota es por arriba.

Las formas de `routing` estan copiadas de `examples/shows/01-tour.spectra`, no
deducidas: `routing` es un blob opaco (`core/src/show_io.cpp:86`) que interpreta
`BusManager::apply_routing` (`host/src/bus_manager.cpp:50-58`) clave por clave,
asi que un `monitoring` mal escrito cae al default del gestor y deja el bus sin
monitorizar, en silencio.
"""
import json

LIST_ID = "suite-list"

# Al unity y sin balance a proposito: el tap se sienta aguas arriba del volumen
# de la fuente de bus, de modo que el fader no puede mover ningun numero medido.
BUSES = [
    {"id": "main", "name": "Main", "volume": 1.0, "mute": False,
     "balance": 0.0, "routing": {}},
    {"id": "fx", "name": "FX", "volume": 1.0, "mute": False,
     "balance": 0.0, "routing": {}},
    {"id": "monitor", "name": "Monitor", "volume": 1.0, "mute": False,
     "balance": 0.0, "routing": {"monitoring": "monitor_only", "tracks": 2}},
]


def _cue(cue_id, name, type_, target, params, pre_wait_ms, children,
         group_mode="none"):
    return {"id": cue_id, "number": "0", "name": name, "notes": "", "color": 0,
            "type": type_, "target": target, "pre_wait_ms": pre_wait_ms,
            "post_wait_ms": 0, "next_action": "do_nothing",
            "retrigger": "restart", "armed": True, "group_mode": group_mode,
            "children": children, "params": params}


def audio_cue(cue_id, name, target, params, pre_wait_ms=0):
    return _cue(cue_id, name, "audio", target, params, pre_wait_ms, [])


def video_cue(cue_id, name, target, params, pre_wait_ms=0):
    return _cue(cue_id, name, "video", target, params, pre_wait_ms, [])


def group_cue(cue_id, name, children, mode="timeline"):
    return _cue(cue_id, name, "group", "", {}, 0, children, group_mode=mode)


def _numbered(cue, number):
    """La cue con su numero, y los hijos con el decimal debajo del suyo.

    Sin `number`, `cue_from_json` parsea "0" para todas (`show_io.cpp:324`).
    """
    out = dict(cue)
    out["number"] = number
    out["children"] = [_numbered(c, f"{number}.{n + 1}")
                       for n, c in enumerate(cue.get("children", []))]
    return out


def build_show(scenarios):
    cues = []
    for sc in scenarios:
        cues.extend(sc.cues())
    return {"format_version": 3,
            "name": "Spectra audio suite",
            "active_list_id": LIST_ID,
            "active_set_id": "",
            "button_sets": [],
            "buses": [dict(b) for b in BUSES],
            "lists": [{"id": LIST_ID, "name": "Suite",
                       "cues": [_numbered(c, str(n + 1))
                                for n, c in enumerate(cues)]}]}


def write_show(scenarios, path):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(build_show(scenarios), f, indent=2)
    return path
```

- [ ] **Step 4: Correr los tests y ver que pasan**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: PASS, 11 casos

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/suite_show.py tools/audio_bench/test_suite_show.py
git commit -m "feat(bench): the show the suite measures against"
```

---

### Task 2: La guarda contra el show mal cargado

Compara lo declarado con lo que el host cargó. No puede cazar una clave de param mal escrita —
`show_io` guarda `params` verbatim (`core/src/show_io.cpp:345`) y `audio_params_from_cue` aplica
defaults en silencio (`host/src/audio_params.cpp:18-52`)— y por eso la lista blanca de claves es un
test aparte, en la tarea 6.

**Files:**
- Modify: `tools/audio_bench/suite_show.py`
- Test: `tools/audio_bench/test_suite_show.py`

**Interfaces:**
- Consumes: `audio_cue`, `group_cue` de la tarea 1.
- Produces: `verify_show(declared, loaded) -> list[str]`, lista vacía cuando todo cuadra.
  `declared` es una lista de cues como las que devuelve `cues()`; `loaded` es el dict del show
  cargado, con su clave `lists`.

- [ ] **Step 1: Escribir los tests que fallan**

```python
# --- al final de test_suite_show.py ---
from suite_show import verify_show


def _loaded(cues):
    return {"lists": [{"id": LIST_ID, "cues": cues}]}


def test_a_show_that_came_back_as_declared_has_nothing_to_say():
    declared = [audio_cue("a", "a", "x.wav", {"volume": 1.0, "loop": True})]
    assert verify_show(declared, _loaded(declared)) == []


def test_a_missing_cue_is_reported_by_id():
    declared = [audio_cue("a", "a", "x.wav", {})]
    problems = verify_show(declared, _loaded([]))
    assert len(problems) == 1
    assert "a" in problems[0]


def test_a_changed_target_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {})]
    got = [audio_cue("a", "a", "otro.wav", {})]
    assert any("target" in p for p in verify_show(declared, _loaded(got)))


def test_a_changed_type_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {})]
    got = [video_cue("a", "a", "x.wav", {})]
    assert any("type" in p for p in verify_show(declared, _loaded(got)))


def test_a_param_with_another_value_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {"volume": 1.0})]
    got = [audio_cue("a", "a", "x.wav", {"volume": 0.5})]
    assert any("volume" in p for p in verify_show(declared, _loaded(got)))


def test_a_param_the_host_dropped_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {"loop_end_ms": 2000})]
    got = [audio_cue("a", "a", "x.wav", {})]
    assert any("loop_end_ms" in p for p in verify_show(declared, _loaded(got)))


def test_a_param_the_host_added_is_not_a_discrepancy():
    # The comparison is one-directional on purpose: the host fills defaults the
    # suite never declared, and calling those a defect would leave every
    # scenario unmeasured.
    declared = [audio_cue("a", "a", "x.wav", {"volume": 1.0})]
    got = [audio_cue("a", "a", "x.wav", {"volume": 1.0, "rate": 1.0})]
    assert verify_show(declared, _loaded(got)) == []


def test_a_group_that_lost_a_child_is_reported():
    kid = audio_cue("kid", "kid", "x.wav", {})
    declared = [group_cue("g", "g", [kid])]
    got = [group_cue("g", "g", [])]
    assert any("hijos" in p for p in verify_show(declared, _loaded(got)))


def test_a_child_is_checked_like_any_other_cue():
    kid = audio_cue("kid", "kid", "x.wav", {"volume": 1.0})
    broken = audio_cue("kid", "kid", "x.wav", {"volume": 0.25})
    assert any("volume" in p
               for p in verify_show([group_cue("g", "g", [kid])],
                                    _loaded([group_cue("g", "g", [broken])])))


def test_a_float_that_survived_a_json_round_trip_is_not_a_discrepancy():
    declared = [audio_cue("a", "a", "x.wav", {"volume": 0.1 + 0.2})]
    got = [audio_cue("a", "a", "x.wav", {"volume": 0.30000000000000004})]
    assert verify_show(declared, _loaded(got)) == []
```

- [ ] **Step 2: Correr los tests y ver que fallan**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: FAIL con `ImportError: cannot import name 'verify_show'`

- [ ] **Step 3: Escribir la guarda**

```python
# --- añadir a suite_show.py ---

def _flatten(cues):
    """Cue id -> cue, bajando por los hijos."""
    out = {}
    for c in cues:
        out[c["id"]] = c
        out.update(_flatten(c.get("children", [])))
    return out


def _same(a, b):
    """Si dos valores declarados y cargados dicen lo mismo.

    Los numeros con tolerancia: el valor da una vuelta por JSON y por el doble
    de C++, y una comparacion exacta convertiria eso en un defecto del producto.
    """
    if isinstance(a, bool) or isinstance(b, bool):
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return abs(a - b) <= 1e-9 * max(1.0, abs(a), abs(b))
    if isinstance(a, dict) and isinstance(b, dict):
        return all(k in b and _same(v, b[k]) for k, v in a.items())
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(_same(x, y) for x, y in zip(a, b))
    return a == b


def verify_show(declared, loaded):
    """Que se declaro y no volvio igual del show que el host cargo.

    En un solo sentido: el host rellena defaults que la suite nunca declaro, y
    llamar defecto a eso dejaria todos los escenarios sin medir.

    No caza una clave de param mal escrita. `show_io` guarda `params` verbatim
    (`core/src/show_io.cpp:345`) y `audio_params_from_cue` la ignora aplicando
    su default (`host/src/audio_params.cpp:18-52`), asi que declarado y cargado
    coinciden aunque la clave no sirva para nada. Eso lo cubre el test de lista
    blanca, y en ultima instancia el criterio que depende del param.
    """
    have = _flatten([c for lst in loaded.get("lists", [])
                     for c in lst.get("cues", [])])
    bad = []
    for cue_id, cue in _flatten(declared).items():
        got = have.get(cue_id)
        if got is None:
            bad.append(f"{cue_id}: no esta en el show cargado")
            continue
        if got.get("type") != cue["type"]:
            bad.append(f"{cue_id}: type {got.get('type')!r}, "
                       f"declarado {cue['type']!r}")
        if got.get("target") != cue["target"]:
            bad.append(f"{cue_id}: target {got.get('target')!r}, "
                       f"declarado {cue['target']!r}")
        loaded_params = got.get("params", {})
        for k, v in cue["params"].items():
            if k not in loaded_params:
                bad.append(f"{cue_id}: falta el param {k}")
            elif not _same(v, loaded_params[k]):
                bad.append(f"{cue_id}: param {k} = {loaded_params[k]!r}, "
                           f"declarado {v!r}")
        want = [c["id"] for c in cue.get("children", [])]
        mine = [c.get("id") for c in got.get("children", [])]
        if want != mine:
            bad.append(f"{cue_id}: hijos {mine}, declarados {want}")
    return bad
```

- [ ] **Step 4: Correr los tests y ver que pasan**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: PASS, 21 casos

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/suite_show.py tools/audio_bench/test_suite_show.py
git commit -m "feat(bench): what the loaded show does not say back"
```

---

### Task 3: `cues()` y `fires()` en la base y en los cinco escenarios de una cue

Se añaden **junto a** `build()`, que sigue en pie: la suite sigue corriendo como hoy y los tests
siguen verdes. El cambio de corredor es la tarea 7.

**Files:**
- Modify: `tools/audio_bench/scenarios/base.py`
- Modify: `tools/audio_bench/scenarios/buffer.py`
- Modify: `tools/audio_bench/scenarios/loop.py`
- Modify: `tools/audio_bench/scenarios/envelopes.py`
- Modify: `tools/audio_bench/scenarios/routing.py`
- Modify: `tools/audio_bench/scenarios/streaming.py`
- Test: `tools/audio_bench/test_suite_show.py`

**Interfaces:**
- Consumes: `audio_cue` de la tarea 1.
- Produces: `Scenario.cues() -> list[dict]` y `Scenario.fires() -> str | None` en los cinco.
  Ids: `suite-loop`, `suite-envelopes`, `suite-routing`, `suite-streaming`. `buffer` no declara
  ninguna.

- [ ] **Step 1: Escribir los tests que fallan**

```python
# --- al final de test_suite_show.py ---
from make_material import LOOP_END_MS, LOOP_START_MS
from scenarios.buffer import BufferScenario
from scenarios.envelopes import EnvelopeScenario
from scenarios.loop import LoopScenario
from scenarios.routing import FX_BUS, SENDS, RoutingScenario
from scenarios.streaming import REGION_MS, TURNS, StreamingScenario


def test_the_buffer_scenario_declares_no_cue_and_fires_nothing():
    sc = BufferScenario()
    assert sc.cues() == []
    assert sc.fires() is None


def test_the_loop_cue_declares_the_region_its_criteria_judge_against():
    # The anti-drift check: the params and the bounds that read them have to
    # keep saying the same thing, and nothing else makes that fail loudly.
    sc = LoopScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-loop"
    assert cue["params"]["loop_start_ms"] == LOOP_START_MS
    assert cue["params"]["loop_end_ms"] == LOOP_END_MS
    assert cue["params"]["loop_count"] == sc.loops
    assert cue["params"]["loop"] is True


def test_the_envelope_cue_declares_the_automation_the_criterion_reads():
    sc = EnvelopeScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-envelopes"
    assert cue["params"] == sc.cue_params()
    assert cue["params"]["automation"][0]["target"] == "volume"


def test_the_routing_cue_declares_both_sends_by_bus_id():
    # FX_BUS is the bus ID now, not its name: the show declares it, so there is
    # nothing left to resolve against the snapshot.
    sc = RoutingScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-routing"
    assert FX_BUS == "fx"
    assert {s["bus"]: s["level"] for s in cue["params"]["sends"]} == SENDS


def test_the_streaming_cue_declares_the_region_past_the_ring_cap():
    sc = StreamingScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-streaming"
    assert (cue["params"]["loop_start_ms"],
            cue["params"]["loop_end_ms"]) == REGION_MS
    assert cue["params"]["loop_count"] == TURNS
```

- [ ] **Step 2: Correr los tests y ver que fallan**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: FAIL con `NotImplementedError` en `cues()`

- [ ] **Step 3: Añadir los dos métodos a la base**

En `scenarios/base.py`, dentro de `class Scenario`, junto a `material()`:

```python
    def cues(self):
        """Las cues que este escenario declara en el show.

        Declaradas, no construidas: el editor no entra en el camino de nada que
        se mida. Los grupos traen sus hijos dentro.
        """
        raise NotImplementedError

    def fires(self):
        """El id que el corredor dispara, o None si no dispara nada."""
        raise NotImplementedError
```

- [ ] **Step 4: Declarar las cinco**

`scenarios/buffer.py`:

```python
    def cues(self):
        return []          # mide lo que cuesta abrir el show, no una cue

    def fires(self):
        return None
```

`scenarios/loop.py` (importa `from suite_show import audio_cue` arriba):

```python
    def cues(self):
        return [audio_cue("suite-loop", "suite loop", MATERIAL,
                          {"loop": True, "play_count": 0,
                           "loop_count": self.loops,
                           "loop_start_ms": LOOP_START_MS,
                           "loop_end_ms": LOOP_END_MS,
                           "media_in_ms": 0, "volume": 1.0})]

    def fires(self):
        return "suite-loop"
```

`scenarios/envelopes.py`:

```python
    def cues(self):
        return [audio_cue("suite-envelopes", "suite envelopes", MATERIAL,
                          self.cue_params())]

    def fires(self):
        return "suite-envelopes"
```

`scenarios/routing.py` — además, `FX_BUS` pasa de `"FX"` a `"fx"` y el comentario que lo acompaña se
reescribe, porque la razón vieja (el nombre que el show ya traía) deja de ser cierta:

```python
# El id del bus tal como lo declara el show de la suite. Antes era el NOMBRE
# ("FX") porque el bus lo creaba add_bus acuñando su propio id, y habia que
# resolverlo contra el snapshot. Ahora lo declara el show.
FX_BUS = "fx"
SENDS = {"main": 1.0, FX_BUS: 0.5}
```

```python
    def cues(self):
        return [audio_cue("suite-routing", "suite routing", MATERIAL,
                          self.cue_params())]

    def fires(self):
        return "suite-routing"
```

`scenarios/streaming.py`:

```python
    def cues(self):
        ls, le = REGION_MS
        return [audio_cue("suite-streaming", "suite streaming", MATERIAL,
                          {"loop": True, "play_count": 0, "loop_count": TURNS,
                           "loop_start_ms": ls, "loop_end_ms": le,
                           "media_in_ms": 0, "volume": 1.0})]

    def fires(self):
        return "suite-streaming"
```

- [ ] **Step 5: Actualizar los dos sitios que afirman el literal `"FX"`**

Comprobado en la sesión 124: son exactamente dos, los dos en `test_scenario_routing.py`, y los dos
rompen al cambiar `FX_BUS`.

Línea 8, y el comentario de las líneas 6-7, que deja de ser cierto — ya no hay un bus "que el show
trae con esa caja", lo declara la suite:

```python
def test_every_criterion_reads_from_a_bus_the_show_declares():
    # The bus ID, not its name: the suite's show declares it, so there is
    # nothing left to resolve against the snapshot.
    assert {c.bus for c in RoutingScenario().criteria} == {"main", FX_BUS}
```

Línea 28, que sigue apoyándose en `buses_needed` mientras esa función exista (la tarea 7 la retira y
vuelve a tocar este test):

```python
    assert FX_BUS in buses_needed(ORDER)
```

Añadir `FX_BUS` al import de `scenarios.routing` en ese archivo.

- [ ] **Step 6: Correr el banco entero**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS

- [ ] **Step 7: Commit**

```bash
git add tools/audio_bench/scenarios/base.py tools/audio_bench/scenarios/buffer.py \
        tools/audio_bench/scenarios/loop.py tools/audio_bench/scenarios/envelopes.py \
        tools/audio_bench/scenarios/routing.py tools/audio_bench/scenarios/streaming.py \
        tools/audio_bench/test_scenario_routing.py tools/audio_bench/test_suite_show.py
git commit -m "feat(bench): the five single-cue scenarios declare their cue"
```

---

### Task 4: Los dos escenarios de grupo

`mix` y `load`. Incluye un renombrado obligatorio: `LoadScenario` guarda su recuento en
`self.cues`, que taparía el método nuevo — `sc.cues()` daría `TypeError: 'int' object is not
callable`. Comprobado sobre el registro en esta sesión.

**Files:**
- Modify: `tools/audio_bench/scenarios/mix.py`
- Modify: `tools/audio_bench/scenarios/load.py`
- Test: `tools/audio_bench/test_suite_show.py`

**Interfaces:**
- Consumes: `audio_cue`, `group_cue` de la tarea 1.
- Produces: `LoadScenario.count` (antes `LoadScenario.cues`, entero). Ids: `suite-mix` con hijos
  `suite-mix-0..2`, `suite-load` con hijos `suite-load-0..7`.

- [ ] **Step 1: Escribir los tests que fallan**

```python
# --- al final de test_suite_show.py ---
from scenarios.load import REGIONS_MS, LoadScenario
from scenarios.mix import MEMBER_REGIONS_MS, MixScenario


def test_the_mix_group_starts_every_member_at_the_same_offset():
    sc = MixScenario()
    group = sc.cues()[0]
    assert group["id"] == sc.fires() == "suite-mix"
    assert group["group_mode"] == "timeline"
    assert [c["id"] for c in group["children"]] == \
        [f"suite-mix-{n}" for n in range(sc.members)]
    # Zero is the default; it is declared because the whole question this
    # scenario asks is whether the children start together.
    assert {c["pre_wait_ms"] for c in group["children"]} == {0}


def test_each_mix_member_declares_the_region_its_criterion_judges():
    sc = MixScenario()
    for n, child in enumerate(sc.cues()[0]["children"]):
        ls, le = MEMBER_REGIONS_MS[n]
        assert (child["params"]["loop_start_ms"],
                child["params"]["loop_end_ms"]) == (ls, le)


def test_the_load_group_declares_one_cue_per_count():
    sc = LoadScenario()
    group = sc.cues()[0]
    assert group["id"] == sc.fires() == "suite-load"
    assert len(group["children"]) == sc.count


def test_the_load_cues_are_trimmed_so_their_sum_stays_inside_full_scale():
    # A clipped sum would answer the bus-peak criterion with the scenario's own
    # arithmetic instead of with the product's.
    sc = LoadScenario()
    children = sc.cues()[0]["children"]
    assert {c["params"]["volume"] for c in children} == {round(1.0 / sc.count, 4)}
    assert sum(c["params"]["volume"] for c in children) <= 1.0


def test_each_load_cue_declares_a_region_from_the_list():
    sc = LoadScenario()
    for n, child in enumerate(sc.cues()[0]["children"]):
        ls, le = REGIONS_MS[n % len(REGIONS_MS)]
        assert (child["params"]["loop_start_ms"],
                child["params"]["loop_end_ms"]) == (ls, le)
```

- [ ] **Step 2: Correr los tests y ver que fallan**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: FAIL — `NotImplementedError` en `mix`, y `TypeError: 'int' object is not callable` en
`load`, que es el choque de nombre que la tarea arregla

- [ ] **Step 3: Declarar `mix`**

En `scenarios/mix.py`, con `from suite_show import audio_cue, group_cue` arriba:

```python
    def cues(self):
        children = []
        for n in range(self.members):
            ls, le = MEMBER_REGIONS_MS[n]
            # pre_wait_ms es campo de cue y no param (show_io.cpp), y en un
            # grupo timeline es el desfase del hijo. Cero es el default; se
            # declara porque la pregunta del escenario es si arrancan juntos.
            children.append(audio_cue(f"suite-mix-{n}", f"member {n}",
                                      MEMBER_MATERIAL[n],
                                      {"loop": True, "play_count": 0,
                                       "loop_count": self.loops(),
                                       "loop_start_ms": ls, "loop_end_ms": le,
                                       "media_in_ms": 0, "volume": 1.0},
                                      pre_wait_ms=0))
        return [group_cue("suite-mix", "suite mix", children)]

    def fires(self):
        return "suite-mix"
```

- [ ] **Step 4: Renombrar el recuento de `load` y declararla**

En `scenarios/load.py`, `__init__` pasa a:

```python
    def __init__(self, cues=8):
        # El recuento se guarda como `count` y no como `cues`: el metodo cues()
        # lo taparia, y `sc.cues()` levantaria TypeError sobre un entero.
        self.count = cues
```

Y todo uso de `self.cues` dentro del módulo pasa a `self.count`
(`material()` mientras siga existiendo, el bucle de `build()`, y el `volume`).

```python
    def cues(self):
        children = []
        for n in range(self.count):
            ls, le = REGIONS_MS[n % len(REGIONS_MS)]
            children.append(audio_cue(f"suite-load-{n}", f"load {n}",
                                      MATERIAL[n % len(MATERIAL)],
                                      {"loop": True, "play_count": 0,
                                       "loop_count": 0,
                                       "loop_start_ms": ls, "loop_end_ms": le,
                                       "media_in_ms": 0,
                                       "volume": round(1.0 / self.count, 4)},
                                      pre_wait_ms=0))
        return [group_cue("suite-load", "suite load", children)]

    def fires(self):
        return "suite-load"
```

- [ ] **Step 5: Correr el banco entero**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS. `test_scenario_load.py` no menciona `.cues` — comprobado en la sesión 124—, así que
el renombrado no sale del módulo del escenario.

- [ ] **Step 6: Commit**

```bash
git add tools/audio_bench/scenarios/mix.py tools/audio_bench/scenarios/load.py \
        tools/audio_bench/test_suite_show.py
git commit -m "fix(bench): the load count stops shadowing the cues method"
```

---

### Task 5: `video` en dos cues

La única del lote que cambia de forma: hoy la segunda pasada re-edita la misma cue a mitad del tramo
(`scenarios/video_sync.py:159`), y ese `edit_cues` es editor dentro de lo medido.

**Files:**
- Modify: `tools/audio_bench/scenarios/video_sync.py`
- Test: `tools/audio_bench/test_suite_show.py`

**Interfaces:**
- Consumes: `video_cue` de la tarea 1.
- Produces: ids `suite-video-left` y `suite-video-right`.

- [ ] **Step 1: Escribir los tests que fallan**

```python
# --- al final de test_suite_show.py ---
from scenarios.video_sync import VideoSyncScenario


def test_video_declares_two_cues_panned_opposite_ways():
    # Two cues rather than one edited mid-stretch: the criterion reads the RMS
    # ratio between the two passes, not how they were asked for, so the editor
    # can leave the measured path entirely.
    sc = VideoSyncScenario()
    left, right = sc.cues()
    assert left["id"] == sc.fires() == "suite-video-left"
    assert right["id"] == "suite-video-right"
    assert left["params"] == sc.cue_params(sc.pan)
    assert right["params"] == sc.cue_params(-sc.pan)


def test_both_video_cues_point_at_the_same_clip():
    left, right = VideoSyncScenario().cues()
    assert left["target"] == right["target"]
    assert left["type"] == right["type"] == "video"
```

- [ ] **Step 2: Correr los tests y ver que fallan**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: FAIL con `NotImplementedError`

- [ ] **Step 3: Declarar las dos y reescribir `during()`**

En `scenarios/video_sync.py`, con `from suite_show import video_cue` arriba:

```python
LEFT = "suite-video-left"
RIGHT = "suite-video-right"
```

```python
    def cues(self):
        return [video_cue(LEFT, "suite video left", CLIP,
                          self.cue_params(self.pan)),
                video_cue(RIGHT, "suite video right", CLIP,
                          self.cue_params(-self.pan))]

    def fires(self):
        return LEFT

    def during(self, panel):
        """La segunda pasada, panorimizada al otro lado, dentro del mismo tramo.

        Dos cues y no una editada a media pasada: el criterio lee la razon de
        RMS entre las dos pasadas y no como se pidieron, asi que el editor sale
        entero del camino de lo medido. Diferencia conocida contra el metodo
        viejo: la segunda cue entra en frio donde antes se re-disparaba
        caliente.
        """
        time.sleep(PASS_S)
        panel.cmd({"cmd": "stop_cue", "cue_id": LEFT})
        time.sleep(GAP_S)
        panel.cmd({"cmd": "play_cue", "cue_id": RIGHT})
        time.sleep(PASS_S)
```

- [ ] **Step 4: Correr el banco entero**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/scenarios/video_sync.py tools/audio_bench/test_suite_show.py
git commit -m "feat(bench): the video pan measured with two cues, not an edit"
```

---

### Task 6: El show real, comprobado en frío

Todo lo anterior se probó con escenarios de mentira o de uno en uno. Aquí se comprueba el show que
va a correr: el que sale del registro entero.

**Files:**
- Test: `tools/audio_bench/test_suite_show.py`

**Interfaces:**
- Consumes: `build_show` (tarea 1), `cues()`/`fires()` de las tareas 3-5, `BUSES` (tarea 1).
- Produces: nada de código; es la red que sostiene el resto del plan.

- [ ] **Step 1: Escribir los tests**

```python
# --- al final de test_suite_show.py ---
from scenarios import ORDER

# Las claves de param que el host lee de verdad, de
# `host/src/audio_params.cpp:18-52` y de `lane_points` en `audio_cue.cpp:38-39`.
# Escritas aqui y no sacadas del C++ por grep: un grep que se rompe con un
# cambio de formato del codigo deja el test pasando por accidente.
#
# Es la unica red que caza una clave mal escrita antes de pagar una tanda de
# 300 s. verify_show no puede: `params` se guarda verbatim (show_io.cpp:345) y
# audio_params_from_cue aplica su default en silencio.
PARAM_KEYS = {"loop", "play_count", "rate", "sends", "bus", "volume",
              "media_in_ms", "media_out_ms", "loop_start_ms", "loop_end_ms",
              "loop_count", "automation"}
MONITORING = {"none", "monitor_only", "monitor_and_output"}


def _all_cues(show):
    def walk(cues):
        for c in cues:
            yield c
            yield from walk(c.get("children", []))
    return list(walk([c for l in show["lists"] for c in l["cues"]]))


def test_the_batch_show_declares_nineteen_cues():
    assert len(_all_cues(build_show(ORDER))) == 19


def test_no_two_cues_share_an_id():
    ids = [c["id"] for c in _all_cues(build_show(ORDER))]
    assert len(ids) == len(set(ids))


def test_every_fired_id_is_a_cue_in_the_show():
    show = build_show(ORDER)
    ids = {c["id"] for c in _all_cues(show)}
    for sc in ORDER:
        if sc.fires() is not None:
            assert sc.fires() in ids, f"{sc.name} dispara un id que no existe"


def test_every_target_exists_on_disk():
    # A target that is not there gets relinked at load (show_io.cpp:261-268),
    # which would rewrite the path under the suite without saying so.
    for c in _all_cues(build_show(ORDER)):
        if c["type"] != "group":
            assert os.path.isfile(c["target"]), f"{c['id']}: {c['target']}"


def test_every_declared_param_key_is_one_the_host_reads():
    for c in _all_cues(build_show(ORDER)):
        unknown = set(c["params"]) - PARAM_KEYS
        assert not unknown, f"{c['id']} declara {unknown}"


def test_no_cue_in_the_batch_show_declares_duration_ms():
    for c in _all_cues(build_show(ORDER)):
        assert "duration_ms" not in c


def test_the_bus_list_covers_every_bus_any_scenario_reads():
    # It may carry more -- the monitoring bus is declared for the buffer
    # criterion and no criterion reads its derivation -- but never fewer.
    declared = {b["id"] for b in BUSES}
    for sc in ORDER:
        assert set(sc.buses) <= declared, f"{sc.name} lee un bus sin declarar"


def test_no_two_buses_land_on_the_same_derivation_file():
    # Windows filenames are not case sensitive, and both taps open the file
    # with "wb": what is left is neither bus (measured in s123).
    names = [os.path.normcase("Spectra Bus: " + b["name"]) for b in BUSES]
    assert len(names) == len(set(names))


def test_every_bus_routing_uses_keys_the_manager_reads():
    # apply_routing reads "tracks" and "monitoring" and falls back to the
    # manager's default on anything else (bus_manager.cpp:50-58), so a mistyped
    # key leaves the bus quietly unrouted and verify_show cannot see it.
    for b in BUSES:
        assert set(b["routing"]) <= {"tracks", "monitoring"}
        if "monitoring" in b["routing"]:
            assert b["routing"]["monitoring"] in MONITORING
        if "tracks" in b["routing"]:
            assert isinstance(b["routing"]["tracks"], int)


def test_a_show_built_for_one_scenario_carries_only_its_cues():
    show = build_show([sc for sc in ORDER if sc.name == "loop"])
    assert [c["id"] for c in _all_cues(show)] == ["suite-loop"]
```

- [ ] **Step 2: Correr los tests**

Run: `python -m pytest tools/audio_bench/test_suite_show.py -q`
Expected: PASS. Si `test_the_batch_show_declares_nineteen_cues` falla, contar antes de tocar el
número: 1 (loop) + 4 (mix) + 1 (envelopes) + 1 (routing) + 2 (video) + 1 (streaming) + 9 (load) = 19,
con `buffer` a cero.

**`test_every_target_exists_on_disk` depende de material que no está en git**, y conviene saberlo
antes de leerlo como un fallo del plan. Comprobado en la sesión 124: `host/data/video/clip.mp4` sí
está trackeado, pero los wav de `poc/tools/` los ignora `poc/.gitignore:34`. Se regeneran con
`make_material.py`, que escribe **en el directorio actual**, así que hay que correrlo desde ahí:

```bash
cd poc/tools && python ../../tools/audio_bench/make_material.py
```

En este árbol ya están (generados el 2026-08-16), así que el test debería pasar sin hacer nada.

- [ ] **Step 3: Commit**

```bash
git add tools/audio_bench/test_suite_show.py
git commit -m "test(bench): the batch show, checked before a batch pays for it"
```

---

### Task 7: El corredor abre el show propio

El cambio grande. A partir de aquí el editor no interviene en ninguna medida.

**Files:**
- Modify: `tools/audio_bench/run_suite.py`
- Modify: `tools/audio_bench/scenarios/base.py`
- Modify: `tools/audio_bench/scenarios/*.py` (retirar `build`, `teardown`, `material`)

**Interfaces:**
- Consumes: `write_show`, `verify_show` (tareas 1-2), `cues()`/`fires()` (tareas 3-5).
- Produces: `open_session(derive_base, show_path)`, `_run_session(scenarios, derive_base, artifacts, show_path)`, `loaded_show(panel)`.

- [ ] **Step 1: Retirar el contrato viejo**

De `scenarios/base.py`, borrar `build()`, `teardown()` y `material()`.

`material()` se va porque no lo llama nadie: comprobado sobre `tools/` entero en la sesión 124, no
aparece fuera de las propias definiciones. Con `cues()` declarando los `target`, su papel lo cubre
`test_every_target_exists_on_disk`.

De los ocho escenarios, borrar sus `build()`, `teardown()` y `material()`, y con ellos `self._cue`
(en `envelopes`, `loop`, `routing`, `streaming`, `video`) y `self._group` (en `mix`, `load`), que
solo servían al teardown.

**Dos atributos privados NO se borran**, y confundirlos con los anteriores rompería dos criterios sin
dejar rastro en ningún test: `loop._prepared` (`scenarios/loop.py:73`, cache de `_trimmed` que evita
volver a escanear 90 s de audio por criterio) y `mix._starts` (`scenarios/mix.py:61`, cache de
`locate_mix`). Son caches de **lectura**, no del ciclo de vida de la cue.

`envelopes.during()` se apoya hoy en `self._cue`. Pasa a la constante, como `video`:

```python
CUE = "suite-envelopes"
```

```python
    def during(self, panel):
        """Pausa, busca justo antes de la marca de cabecera, sigue."""
        time.sleep(PAUSE_AT_S)
        panel.cmd({"cmd": "pause_cue", "cue_id": CUE})
        time.sleep(GAP_MS * 2 / 1000.0)
        panel.cmd({"cmd": "seek_cue", "cue_id": CUE, "position_ms": SEEK_TO_MS})
        panel.cmd({"cmd": "resume_cue", "cue_id": CUE})
```

y `cues()`/`fires()` de la tarea 3 pasan a usar `CUE` en vez del literal.

- [ ] **Step 2: Añadir la lectura del show cargado a `run_suite.py`**

```python
# El snapshot del panel proyecta hoy solo buses y los ids vivos
# (probe_cue_clicks.py:50). El show cargado hace falta entero para comprobarlo
# contra lo declarado, y no se toca ese modulo compartido: la expresion vive
# aqui, sobre panel.ev(), que ya es publica. Son 19 cues.
SHOW_READ = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  return {lists: ((s.show || {}).lists) || []};
})()"""


def loaded_show(panel):
    return panel.ev(SHOW_READ)
```

- [ ] **Step 3: Cambiar `run_batch`**

`run_batch(scenarios, panel, derive_base, log_path, artifacts)` gana la lectura del show una vez, y
la comprobación por escenario junto a las que ya existen:

```python
    rows = []
    paths = bus_paths(panel.snap(), derive_base)
    clobbered = colliding_paths(paths)
    loaded = loaded_show(panel)
    for sc in scenarios:
        missing = [b for b in sc.buses if b not in paths]
        if missing:
            print(f"[{sc.name}] no medido: sin bus {missing}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
        shared = [b for b in sc.buses if paths[b] in clobbered]
        if shared:
            print(f"[{sc.name}] no medido: dos buses escriben la misma "
                  f"derivacion {shared}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
        # El show se lee una vez por sesion y se reparte por escenario: asi solo
        # queda sin medir el que declaro la cue que no volvio.
        problems = verify_show(sc.cues(), loaded)
        if problems:
            print(f"[{sc.name}] no medido: el show cargado no coincide con lo "
                  f"declarado: {problems}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
```

Dentro del `try`, `fired = sc.build(panel)` pasa a `fired = sc.fires()`. En el `finally`, el bloque
`try: sc.teardown(panel)` desaparece entero; el `time.sleep(SETTLE_S)` **se queda**, con su
comentario, que es lo que da tiempo a que la línea de holgura aterrice dentro de la ventana.

- [ ] **Step 4: Cambiar `open_session` y `_run_session`**

```python
def open_session(derive_base, show_path):
    """Arranca OBS y abre el show de la tanda. Los buses vienen dentro."""
    proc, log = launch(derive_base)
    panel = Panel()
    panel.cmd({"cmd": "open_show", "path": show_path, "force": True,
               "from_autosave": False})
    time.sleep(SETTLE_S)
    panel.cmd({"cmd": "panic"})
    time.sleep(SETTLE_S)
    return proc, log, panel


def _run_session(scenarios, derive_base, artifacts, show_path):
    proc, log, panel = open_session(derive_base, show_path)
    try:
        rows = run_batch(scenarios, panel, derive_base, log, artifacts)
        return rows, obs_version(open(log, errors="ignore").read())
    finally:
        if not close(proc):
            print("WARNING: OBS is still up; the next batch will refuse to start",
                  file=sys.stderr)
```

Borrar `ensure_buses()` y `buses_needed()`, y la constante `SHOW`.

`bus_paths()` **no se toca**, y esto corrige al spec, que decía que se simplificaba quitándole el
indexado por nombre. Comprobado en la sesión 124: `test_run_suite.py:78-84` documenta ese indexado
con un caso —un bus alcanzable por su nombre además de por su id— y quitarlo sería borrar una prueba
a cambio de nada. Sigue siendo la guarda de un bus cuyo id la suite no predice.

Al retirar `buses_needed()` hay que volver a `test_scenario_routing.py:28`, que la usa. Pasa a
apoyarse en lo que ahora declara el show:

```python
def test_the_show_declares_the_bus_this_scenario_reads():
    assert FX_BUS in {b["id"] for b in BUSES}
```

con `from suite_show import BUSES` en ese archivo, y quitando el import de `buses_needed`.

`test_run_suite.py` no menciona `ensure_buses`, `buses_needed` ni `aside_autosave` —comprobado en la
sesión 124—, así que retirarlas no toca ese archivo.

- [ ] **Step 5: Cambiar `main()`**

Quitar la llamada a `aside_autosave()` y su import; el import pasa a `from probe_cue_clicks import
Panel`. Después de crear la carpeta de artefactos:

```python
    # Un show por tanda, y las dos sesiones abren el mismo. La del bufer tiene
    # que abrir el show completo: lo que mide es lo que cuestan abrirlo y
    # construir los buses, y un show recortado le haria medir otra cosa.
    #
    # Despues de la comprobacion del dll: una tanda que va a abortar por binario
    # viejo no deja un show huerfano.
    show_path = write_show(scenarios, os.path.join(artifacts, "suite.spectra"))
```

Las dos llamadas pasan a `_run_session([sc], derive_base, artifacts, show_path)` y
`_run_session(shared, derive_base, artifacts, show_path)`. La cabecera gana `"show": show_path`.

- [ ] **Step 6: Reescribir las cabeceras que el cambio deja falsas**

Tres docstrings describen el contrato viejo y pasan a mentir. En este proyecto un comentario tiene
que ser cierto, así que se reescriben en la misma tarea que los invalida, no en una batida futura.

`scenarios/base.py`, cabecera del módulo. Hoy empieza con "A scenario builds its cues on the bridge,
fires, waits out its audio and stops":

```python
"""What every scenario looks like.

A scenario DECLARES its cues -- the batch's show carries them -- fires one, waits
out its audio and stops. It never creates, edits or removes a cue, and it never
launches OBS or touches a bus: the tap is created with the bus and the derivation
file is named after it and opened with "wb", so a bus recreated under the same
name truncates the file and takes every earlier scenario's stretch with it.
"""
```

`run_suite.py`, cabecera del módulo. Hoy dice "It creates every bus any scenario will need, once, at
session start, and destroys none of them":

```python
"""One batch: one OBS process per session, several scenarios inside, one report.

The runner is the only piece that knows about processes and about the show. The
buses come declared in the show the batch generates, so nothing here creates one
and nothing destroys one: the tap is created with the bus and named after it, so
a recreated bus truncates the derivation.
"""
```

El resto de esa cabecera —los artefactos que no se borran, las rutas absolutas, el uso— se conserva
tal cual.

`run_suite.bus_paths()`, cuyo segundo párrafo explica el indexado por nombre "because add_bus mints
its own id". `add_bus` sale del banco en esta tarea, así que la razón pasa a ser la que queda:

```python
    Keyed by name as well as by id because a bus the suite did not declare -- one
    the user's own show brought -- can only be named. An id already in the map
    wins: ids are what the show speaks.
```

Y el razonamiento del grupo timeline que hoy vive en `mix.build()` —"the only way through the bridge
to fire N cues without N round trips between them"— se muda al `cues()` de la tarea 4, reescrito:
ya no hay ida y vuelta que ahorrar, y lo que queda cierto es que un grupo timeline arranca a todos
sus hijos a la vez y el `pre_wait_ms` de cada uno es su desfase.

- [ ] **Step 7: Comprobar que no queda editor en el banco**

Run: `grep -rn "add_cue\|edit_cues\|remove_cue\|add_bus" tools/audio_bench/`
Expected: sin resultados. Es la comprobación de que el plan hizo lo que dice su título.

- [ ] **Step 8: Correr el banco entero**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS. Los nueve `test_scenario_*.py` no llaman a `build`, `teardown` ni `material`
—comprobado en la sesión 124—, así que no deberían moverse; los dos que leen `cue_params()`
(`test_scenario_envelopes.py:38`, `test_scenario_routing.py:36`) siguen valiendo porque ese método
sobrevive dentro de `cues()`.

- [ ] **Step 9: Commit**

```bash
git add tools/audio_bench/run_suite.py tools/audio_bench/scenarios/
git commit -m "refactor(bench): the runner opens a show of its own"
```

---

### Task 8: El show en la cabecera del informe

**Files:**
- Modify: `tools/audio_bench/report.py`
- Test: `tools/audio_bench/test_report.py`

**Interfaces:**
- Consumes: la clave `show` que `main()` mete en la cabecera (tarea 7).
- Produces: nada nuevo; `_HEADER_KEYS` no cambia.

- [ ] **Step 1: Escribir los tests que fallan**

```python
# --- añadir a test_report.py ---

def test_the_header_names_the_show_the_batch_measured_against():
    header = {"obs": "32.2.2", "dll": "2026-08-21 01:13", "machine": "box",
              "seconds": 298.4, "show": r"C:\Temp\audio-suite-x\suite.spectra"}
    assert "suite.spectra" in render_text(header, [])


def test_two_batches_are_not_called_incomparable_just_for_their_show_path():
    # The show path carries the batch timestamp, so it changes every batch.
    # In _HEADER_KEYS it would fire the warning always, and a warning that
    # always fires is one everybody learns to ignore.
    a = {"header": {"obs": "32.2.2", "dll": "d", "machine": "box",
                    "show": "a.spectra"}, "rows": []}
    b = {"header": {"obs": "32.2.2", "dll": "d", "machine": "box",
                    "show": "b.spectra"}, "rows": []}
    assert "cabeceras difieren" not in compare(a, b)


def test_a_report_written_before_the_show_key_existed_still_renders():
    header = {"obs": "32.2.2", "dll": "d", "machine": "box", "seconds": 1.0}
    render_text(header, [])
```

- [ ] **Step 2: Correr los tests y ver que fallan**

Run: `python -m pytest tools/audio_bench/test_report.py -q`
Expected: FAIL en el primero: la ruta del show no aparece en la salida

- [ ] **Step 3: Cambiar `render_text`**

```python
def render_text(header, rows):
    out = [f"OBS {header['obs']}  dll {header['dll']}  "
           f"maquina {header['machine']}  {header['seconds']:.1f} s",
           f"show {header.get('show', '-')}"]
```

Con `.get` y no `header['show']`: un informe escrito antes de que esta clave existiera se sigue
pudiendo renderizar, y `compare` los lee.

`_HEADER_KEYS` no se toca. La ruta del show es evidencia de contra qué se midió, no un motivo para
declarar dos tandas incomparables.

- [ ] **Step 4: Correr los tests y ver que pasan**

Run: `python -m pytest tools/audio_bench -q`
Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/report.py tools/audio_bench/test_report.py
git commit -m "feat(bench): the report names the show it measured against"
```

---

### Task 9: La tanda de validación

Lo único que puede decir si el show propio reproduce lo que reproducía el editor. Nada de esto se
mide offline.

**Files:**
- Modify: `docs/archive/poc-resultados.md` (duodécima tanda)
- Modify: `state.md` (History y TODO)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: el informe de la tanda, en `%TEMP%`.

- [ ] **Step 1: Comprobar que el dll desplegado está al día**

El corredor aborta si no lo está, y con razón: s121 midió un binario viejo durante tres vueltas. Si
aborta, desplegar el dll antes de seguir; este plan no toca C++, así que el dll de s123 debería
valer.

- [ ] **Step 2: Cerrar OBS y correr la tanda entera**

Run: `python tools/audio_bench/run_suite.py`
Expected: los 19 criterios medidos. Tiempo esperado, del orden de los 298,4 s de s123.

- [ ] **Step 3: Comparar contra s123**

Run: `python tools/audio_bench/run_suite.py --compare <informe-s123>.json <informe-nuevo>.json`

Si la carpeta de s123 ya no está en `%TEMP%`, la comparación se hace criterio a criterio contra el
`origin` de cada `Bound`, que lleva el número de s123 escrito.

Criterio de aceptación: **los 19 en verde con los mismos márgenes**.

Los tres puntos a mirar, que son cambios reales y no ruido:
- **C5, búfer.** Es el que depende de los buses. Con los tres declarados debería seguir donde estaba
  (0, 64 y 149 ms en las tandas conocidas). Si se hunde a cero, sospechar del bus de monitorización.
- **El pan de vídeo.** La segunda cue entra en frío donde antes se re-disparaba caliente.
- **La holgura del primer escenario de la sesión compartida.** Las 19 cues coexisten desde que se
  abre el show y `snapshot_json` calcula la duración natural de todas
  (`host/src/bridge_snapshot.cpp:69-71`).

Un número que se mueva se investiga. **No se reajusta ninguna cota** para taparlo.

- [ ] **Step 4: Escribir la tanda en `docs/archive/poc-resultados.md`**

Duodécima tanda: cabecera con OBS, dll, máquina y **ruta del show**, los 19 criterios con su número
y su margen, y qué se movió respecto de s123.

- [ ] **Step 5: Actualizar `docs/build-notes.md`**

La sección "La suite de audio" (`docs/build-notes.md:238-266`) describe la tanda y sus artefactos.
Dos cambios:

- La lista de artefactos gana el show generado: hoy dice "las derivaciones por bus, un recorte por
  escenario y `report.json`", y ahora también `suite.spectra`, que es contra lo que se midió.
- Una línea sobre de dónde sale el show: generado por tanda, no commiteado, porque sus `target` son
  rutas absolutas al material.

No tocar el resto de la sección: los códigos de salida, la regla de OBS cerrado y la de no compilar
mientras corre siguen valiendo igual.

- [ ] **Step 6: Cerrar en `state.md`**

- History: entrada de la sesión con lo ocurrido.
- TODO: sale la entrada del show propio. Sale también **la causa de los autosaves**: el arnés ya no
  abre `01-tour.spectra`, así que no genera ninguno.
- Comprobar si sigue abierto el TODO de los dos buses que comparten derivación en Windows: el show
  propio no lo arregla —el defecto está en `derivation_file_name`, no en quién nombra el bus— pero
  ahora los nombres los elige la suite y ya no puede tropezar sola. La entrada se reescribe, no se
  cierra.

- [ ] **Step 7: Commit**

```bash
git add docs/archive/poc-resultados.md state.md
git commit -m "docs(s124): the suite measured against a show of its own"
```

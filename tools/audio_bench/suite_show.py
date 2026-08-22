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


def show_from_cues(cues, buses=None, name="Spectra audio suite"):
    """A show around a list of cues. The batch is one caller; a probe that needs
    its own rig -- one cue, one bus -- is another, and neither should be writing
    the shape of a show file out by hand."""
    return {"format_version": 3,
            "name": name,
            "active_list_id": LIST_ID,
            "active_set_id": "",
            "button_sets": [],
            "buses": [dict(b) for b in (BUSES if buses is None else buses)],
            "lists": [{"id": LIST_ID, "name": "Suite",
                       "cues": [_numbered(c, str(n + 1))
                                for n, c in enumerate(cues)]}]}


def build_show(scenarios):
    cues = []
    for sc in scenarios:
        cues.extend(sc.cues())
    return show_from_cues(cues)


def write_show(scenarios, path):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(build_show(scenarios), f, indent=2)
    return path


def _flatten(cues):
    """Cue id -> cue, bajando por los hijos."""
    out = {}
    for c in cues:
        out[c["id"]] = c
        out.update(_flatten(c.get("children", [])))
    return out


def _same(a, b):
    """Si dos valores declarado y cargado dicen lo mismo.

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

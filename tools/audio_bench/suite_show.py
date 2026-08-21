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

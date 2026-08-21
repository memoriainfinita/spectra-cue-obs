# SPDX-License-Identifier: GPL-3.0
"""What a batch says, to a person and to the next batch.

Two batches are comparable only if the header matches: OBS build, dll date and
machine. Without that, two reports from different days are two different things
believing themselves the same.
"""
from dataclasses import asdict

# La ruta del show NO entra aqui, aunque este en la cabecera: lleva la marca
# de tiempo de la carpeta de artefactos y cambia en toda tanda, asi que el aviso
# saltaria siempre y nadie volveria a leerlo. Es evidencia de contra que se
# midio, no un motivo para declarar dos tandas incomparables.
_HEADER_KEYS = ("obs", "dll", "machine")


def _status_text(r):
    if r.status == "unmeasured":
        return "no medido"
    room = "" if r.margin is None else f"  margen {r.margin:+.4g}"
    return f"{'OK' if r.status == 'pass' else 'FALLO'}{room}"


def render_text(header, rows):
    # Con .get y no header['show']: un informe escrito antes de que esta clave
    # existiera se sigue pudiendo renderizar, y compare los lee.
    out = [f"OBS {header['obs']}  dll {header['dll']}  "
           f"maquina {header['machine']}  {header['seconds']:.1f} s",
           f"show {header.get('show', '-')}"]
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

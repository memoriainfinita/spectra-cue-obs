# A0 — la lectura de 31.1.1 verificada contra 32.1.1

Fecha: 2026-08-15 (sesión 108)

OBS instalado verificado por `VersionInfo` del ejecutable de Steam: **32.1.1**, no por lo que dijera
ningún documento. Fuentes de la etiqueta 32.1.1 clonadas con submódulos en
`poc/.deps/obs-studio-32.1.1` (`shared/media-playback` es submódulo y sin `--recurse-submodules`
habría venido vacío).

**Los cuatro archivos difieren entre 31.1.1 y 32.1.1**, así que cada afirmación se verificó por
separado contra el 32.1.1. Un `diff` limpio no era la prueba; que lo afirmado siga en pie, sí.

## Veredicto: 7 de 7 en verde

| # | Afirmación | 31.1.1 | 32.1.1 | Estado |
|---|---|---|---|---|
| 1 | En `mp_media_thread`, la rama `if (seek)` va **antes** de `if (pause) continue;` | seek 797, pause 808 | seek **796**, pause **807** | verde |
| 2 | `mp_media_prepare_frames` calcula `actively_seeking = m->seek_next_ts && m->pause` | 266 | **266** | verde |
| 3 | `mp_media_play_pause` pone `m->reset_ts = !pause`; `reset_ts()` asigna `play_sys_ts = os_gettime_ns()` | 967, 725 | presente, cuerpo idéntico | verde |
| 4 | `add_audio_buffering` en `obs-audio.c`; tope por defecto 45 ticks | 319; obs.c 1577 | **361**; obs.c **1617** | verde |
| 5 | `uint64_diff(in.timestamp, os_time) < MAX_TS_VAR` fija `using_direct_ts = true` | 1476 | **1587** | verde |
| 6 | Ninguna asignación de `total_buffering_ticks` a 0 en todo `libobs/` | ninguna | **ninguna** | verde |
| 7 | `add_audio_buffering` empieza con `if (audio_buffering_maxed(audio)) return;` | 330 | **371** | verde |

## Consecuencias

- El razonamiento del spec se mantiene entero. **No se reabren los caminos 1 ni 4 de s107.**
- La vía C sigue siendo la elegida, y A1 sigue siendo el supuesto que la decide.
- H1 sigue en pie: el criterio de A1 no puede apoyarse en el log. La afirmación 6 y la 7 juntas son
  las que lo dicen — el búfer global es monótono, y con el tope alcanzado no se registra nada.

## Números de línea a corregir en el spec

La tabla "Lo leído en las fuentes de OBS" del spec cita líneas de 31.1.1. Siguen siendo correctas
**para 31.1.1**, que es lo que el spec declara. Las de 32.1.1 quedan aquí y no se sustituyen allí:
el spec documenta contra qué se leyó, y este archivo contra qué se verificó.

# A0 otra vez — ahora contra 32.2.1

Fecha: 2026-08-16 (sesión 109)

Steam actualizó OBS de 32.1.1 a **32.2.1** a la 1:00 del 2026-08-16, cinco minutos después de que
arrancara la sesión que midió la ronda 4. La versión sale del log de OBS (`OBS 32.2.1 (64-bit,
windows)`), y el directorio de instalación está reescrito entero con esa marca de tiempo. Fuentes de
la etiqueta 32.2.1 clonadas con submódulos en `poc/.deps/obs-studio-32.2.1`.

Toda la ronda 4 se midió contra 32.1.1, así que las siete afirmaciones vuelven a estar sin verificar
contra el OBS que va a medir de ahora en adelante.

## Veredicto: 7 de 7 en verde

| # | Afirmación | 32.1.1 | 32.2.1 | Estado |
|---|---|---|---|---|
| 1 | En `mp_media_thread`, la rama `if (seek)` va **antes** de `if (pause) continue;` | seek 796, pause 807 | seek **796**, pause **807** | verde |
| 2 | `mp_media_prepare_frames` calcula `actively_seeking = m->seek_next_ts && m->pause` | 266 | **266** | verde |
| 3 | `mp_media_play_pause` pone `m->reset_ts = !pause`; `reset_ts()` asigna `play_sys_ts = os_gettime_ns()` | presente | **971**, **727** | verde |
| 4 | `add_audio_buffering` en `obs-audio.c`; tope por defecto 45 ticks | 361; obs.c 1617 | **361**; obs.c **1619** | verde |
| 5 | `uint64_diff(in.timestamp, os_time) < MAX_TS_VAR` fija `using_direct_ts = true` | 1587 | **1584**, `using_direct_ts` en **1587** | verde |
| 6 | Ninguna asignación de `total_buffering_ticks` a 0 en todo `libobs/` | ninguna | **ninguna** (10 apariciones, ninguna asigna 0) | verde |
| 7 | `add_audio_buffering` empieza con `if (audio_buffering_maxed(audio)) return;` | 371 | **371** | verde |

## Lo que sí cambió, y no estaba en ninguna de las siete filas

`libobs/obs-audio.c:510-553` y `obs-source.c:416-424`: si una fuente *Audio Output Capture*
comparte dispositivo con el monitoring, OBS la marca como `monitoring_duplicating_source` y
**pone a cero los búferes de mezcla** (`clear_audio_output_buf`) de toda fuente que esté en
`MONITOR_AND_OUTPUT`. Deducido de la lectura, no medido.

No explica las tomas mudas de s108 —las fuentes de la ronda 4 van en `MONITOR_ONLY`, y el monitor
se alimenta del callback de captura (`audio-monitoring/win32/wasapi-output.c:407`), no del búfer de
mezcla—, pero es una trampa directa para cualquier toma **de la mezcla** con el loopback montado, que
es exactamente el rig de A2.

## Consecuencia de la actualización que no es de lectura

Los dos plugins dejaron de cargar (`LoadLibrary failed ... (126)`): importan `avformat-61.dll`,
`avutil-59.dll` y `swresample-5.dll` (FFmpeg 7.1) y la 32.2.1 trae FFmpeg 8 (`avformat-62`,
`avutil-60`, `swresample-6`). Resuelto bajando obs-deps **2026-07-15**, cuyas DLL coinciden una a una
con las instaladas, y recompilando contra ella.

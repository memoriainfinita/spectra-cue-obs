---
created: 2026-07-01
status: ejecutado — hallazgos en investigacion-hallazgos-2.md
---

# Plan de investigación 2 — dominio, vídeo y supuestos restantes

Objetivo: cerrar los supuestos previos al diseño del plugin (brainstorming). Prioridad: A + B + G documental; C–F se apoyan en la PoC y código de referencia.

## A. Dominio QLab

- Modelo de cue: pre-wait, post-wait, auto-continue vs auto-follow, targets, standby/GO
- Tipos de cue: audio, video, fade, group, start/stop/devamp, script, network (OSC/MIDI out)
- Semántica de grupos: timeline vs lista, cues anidados
- Matriz de niveles/routing de audio, curvas de fade
- Qué subconjunto usa la gente realmente (el 20% que cubre el 80% de shows)
- Referencia cruzada: cómo lo modela Linux Show Player (código legible, activo)

## B. Vídeo e imagen

- El hallazgo del canal 63 (investigación 1) vale para audio; el vídeo tiene que renderizarse en el programa
- Cómo mete un plugin vídeo en la salida, opciones a investigar:
  - Escena propia gestionada por el plugin
  - Source overlay global
  - Canales de salida: `MAX_CHANNELS` se documenta como "source channels for output and per display" — puede que un source de vídeo en canal alto se dibuje encima del programa; probar
- Aitum Vertical Canvas como prueba de que un plugin puede tener canvas/output propio

## C. Audio avanzado

- ¿El audio de los canales de salida entra en las pistas de grabación/stream? (routing a tracks)
- Monitor vs output: preescucha para el operador (cascos) sin salir a programa — ¿sirve el "monitor only" de OBS?
- Precisión temporal de fades y waits: timers Qt vs tick de OBS

## D. Persistencia

- Dónde guarda un plugin su "show": obs_data JSON propio vs scene collection
- Qué pasa al cambiar de scene collection — Advanced Scene Switcher ya lo resolvió (código de referencia)

## E. Entrada de control

- Hotkeys de OBS: confirmado en obs-soundboard (investigación 1)
- ¿OSC in? ¿MIDI in? Qué hay en el ecosistema (obs-midi-mg, Companion vía vendor API)

## F. UI en CEF

- ¿La página del panel tiene `window.obsstudio`?
- ¿Drag & drop de archivos desde el explorador al dock?
- ¿Diálogo de "abrir archivo"? Sin esto la UI HTML no puede cargar media y todo pasa por el canal JS→C++

## G. Mercado

- ¿Existe ya un plugin de cues para OBS que ahorre o reoriente el trabajo?

## Método

- A + B + G: búsqueda documental (docs QLab, código LiSP, ecosistema OBS) → `docs/archive/investigacion-hallazgos-2.md`
- B/C/F técnicos: validar en la PoC lo que la documentación no responda
- D y E: código de referencia cuando toquen en el diseño

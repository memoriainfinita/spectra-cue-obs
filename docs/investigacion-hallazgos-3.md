---
created: 2026-07-22
status: completado
responde-a: hueco detectado en sesión — features de QLab no cubiertas por investigacion-hallazgos.md y -2.md
origen: búsquedas web 2026-07-22 (docs oficiales QLab v5, foros/GitHub de OBS) + decisiones del usuario en la sesión
---

# Investigación 3 — features de QLab no cubiertas: modelo de vídeo y tipos de cue

## Motivo

- Las investigaciones 1 y 2 se centraron en media cues (audio/vídeo/imagen) + modelo de secuencia
- QLab tiene un modelo de vídeo de 4 niveles y ~20 tipos de cue no barridos entonces
- Barrido dirigido a: posicionamiento/mapping de vídeo y lista completa de tipos de cue

## A. Modelo de vídeo de QLab v5

Fuente: https://qlab.app/docs/v5/video/video-output/

Jerarquía de 4 niveles (no una superficie plana):

- **Stage** — raster virtual donde se dibujan cues de vídeo/cámara/texto. Ilimitados por workspace
- **Region** — sección de un stage mostrada en un device; hasta 32 mesh splits por region (potencias de dos)
- **Output Route** — conecta regions con devices; aquí vive el warping. Ilimitados
- **Device** — monitor, proyector, Blackmagic (múltiples salidas), NDI, Syphon

Las cues targetean **stages, no devices**. El stage se muestra en los devices vía routes.

Capacidades encima del modelo:

- **Warping** por route: Perspective (default) / Linear / Bézier (superficies curvas, control points elásticos)
- **Edge blending** automático de regiones solapadas (>0% y <90% de solape → feather; gamma de mezcla ajustable)
- **Masking** por imagen en escala de grises (negro = enmascarado, blanco = visible)
- **Per-region warping** con control points; los solapados enlazables entre regiones
- **Scaling** por route: Center / Fit / Stretch / Fill
- **Rotación** 90° por incrementos + espejado para retroproyección, por route

## B. Lo que spectra tiene hoy

- Equivale a **un stage con una region rectangular sin warp**
- Mecanismo: un source en canal alto (Downstream Keyer) sobre el program de OBS
- Geometría vía transform del source: posición, escala, rotación, opacidad, anchor (`GeometryParams`)
- Fill modes: fit / fill / stretch (`enum FillMode` en `obs_backend.h`)
- Sin múltiples superficies, sin warp/corner-pin, sin edge blending, sin masking

## C. Viabilidad en OBS de cada feature de vídeo

Fuentes: obs-shaderfilter (exeldro), StreamFX 3D Transform, Corner-Pin lua (dleiferives/khaver), obs-vertical-canvas (Aitum)

| Feature QLab | Viable en OBS | Vía |
|---|---|---|
| Corner-pin / keystone (1 superficie) | Sí | Shader `corner-pin` (obs-shaderfilter) o StreamFX 3D Transform |
| Bézier / mesh warp | Difícil | Sin nativo; shader propio (`invBilinear`) |
| Edge blending | Difícil | Sin nativo; shader de feather/gamma |
| Masking | Sí | Filtro "Image Mask/Blend" nativo o shader greyscale |
| Múltiples devices (routes→proyectores) | No encaja | OBS ya es la capa de salida (program/virtual cam/projector/NDI) |
| Múltiples surfaces (N geometrías, 1 program) | Viable, complejo | N regiones de render con transform propio dentro del canal alto; rompe "1 cue = 1 geometría" |

Nota multi-canvas: Aitum Vertical prueba que un plugin puede crear canvas/outputs propios, pero es 1 canvas extra; multi-device sería reconstruir el enrutamiento de OBS.

## D. Decisiones de la sesión (usuario)

- **Multi-device: descartado.** El modelo stages→routes→devices de QLab existe porque QLab es el servidor de medios que habla directo con los proyectores; OBS ya ocupa esa capa. No encaja
- **Corner-pin / keystone de una superficie: recomendado.** Mejor relación valor/coste; filtro shader; no toca el modelo de cue (1 cue = 1 source con warp)
- **Multi-surface (dividir un vídeo en dos geometrías): idea parada.** Viable pero de nicho y complica el modelo; sin cola de trabajo, decidir solo ante necesidad real

## E. Tipos de cue de QLab v5 (lista completa)

Fuente: https://qlab.app/docs/v5/

| Categoría | Cue types | Estado en spectra |
|---|---|---|
| Audio | Audio, Mic | Audio hecho; **Mic sin investigar** |
| Vídeo | Video, Camera, Text | Video hecho; **Camera y Text sin investigar** |
| Iluminación | Light | Sin cubrir (§7 salida) |
| Red / show control | Network (OSC/UDP/TCP), MIDI, MIDI File, Timecode | MIDI/OSC básico = Plan 4 TODO; **MIDI File y Timecode sin cubrir** |
| Organización | Group | Hecho |
| Transporte | Start, Stop, Pause, Load, Reset | Cubierto aprox por la cue `control` (start/stop/pause/resume/fade) |
| Otro control | Devamp, GoTo, Target, Arm, Disarm, Wait, Memo | Devamp hecho (s59); arm existe en core (`cue.armed`); GoTo/Target/Wait/Memo sin cubrir |
| Scripting | Script (automatización) | Sin cubrir |

## F. Huecos frente a la investigación previa

- **Cue-types afines de alto valor, fáciles en OBS**: Camera (dshow source), Text (text source), Mic (entrada en vivo a buses)
- **Familia action/integration** (Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo): solapa con §7/Plan 4
- **Vídeo**: corner-pin (recomendado), multi-surface (parado), el resto del mapping (bézier/blend) no priorizado

## Fuentes

- https://qlab.app/docs/v5/video/video-output/
- https://qlab.app/docs/v5/
- https://qlab.app/cookbook/mapping-complexity/
- https://github.com/exeldro/obs-shaderfilter
- https://github.com/dleiferives/Corner-Pin-OBS
- https://github.com/xaymar/obs-streamfx (Filter 3D Transform)
- https://github.com/Aitum/obs-vertical-canvas

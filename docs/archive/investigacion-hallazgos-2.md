---
created: 2026-07-01
status: completado
responde-a: plan-investigacion-2.md
alcance: bloques A, B y G (C–F quedan para PoC y código de referencia)
---

# Investigación 2 — hallazgos: dominio QLab, vídeo, mercado

## A. Dominio QLab (docs oficiales v5)

### Modelo de cue

- Cue = número + nombre + tipo + target (opcional) + duración
  - Media cues heredan la duración del archivo; fade cues 5s por defecto
- Playhead marca la cue "standing by"; GO (espacio) la dispara y avanza el playhead a la siguiente
- Pre-wait: retardo antes de arrancar la cue
- Post-wait: solo tiene sentido con auto-continue
- Auto-continue: disparar la cue arranca también la siguiente (respetando post-wait)
- Auto-follow: la siguiente arranca cuando la actual termina; post-wait = duración, no editable
- Broken cues: si el archivo target desaparece, la cue se rompe y no puede dispararse
- Arm/disarm como mecanismo de bloqueo de ejecución
- Group cues: contenedor de cues para secuencias
- Fuentes: https://qlab.app/docs/v5/fundamentals/cues/, https://qlab.app/docs/v5/fundamentals/cue-sequences/, https://qlab.app/docs/v5/fundamentals/group-cues/

### Audio cues

- Matriz de niveles: filas = canales del archivo de audio, columnas = salidas de cue; crosspoints libres; −inf a +0 dB arrastrando, más de 0 dB a mano
- Envelope de fade integrado en la propia cue: curva custom o lineal, puntos de control editables
- Play count: loops (número entero o infinito); slices: marcas que delimitan secciones con play count propio (0 = saltar sección)
- Rate 0.03–33 (1.0 = normal), con "preserve pitch" opcional
- Fuente: https://qlab.app/docs/v5/audio/audio-cues/

### Fade cues

- Cue separada que targetea otra cue (también patches y maps)
- Fades absolutos vs relativos; en v5 el absoluto supera al relativo
- Curvas editables: eje X tiempo, eje Y % del cambio total; curvas separadas para niveles que suben y que bajan
- "Stop target when done": detener o no la cue target al completar el fade
- Fuente: https://qlab.app/docs/v5/audio/fading-audio/

### Video cues

- Target = archivo + "stage" (superficie de salida: proyector, pantalla, dispositivo virtual)
- Geometría: posición (px relativo al centro del stage), escala, rotación 3D, opacidad 0–100%, anchor
- Fill modes: fit / fill / stretch
- El audio embebido del vídeo se mezcla con los mismos tabs que una audio cue (Levels, Objects, trim, efectos)
- Fuente: https://qlab.app/docs/v5/video/video-cues/

### Cross-check: Linux Show Player

- Propiedades comunes de toda cue: appearance (nombre, nota, colores, fuente), pre-wait, post-wait, next action, fade in/out (duración + curva)
- Next action, 5 valores: Do Nothing / Trigger after post wait / Trigger after the end / Select after post wait / Select after the end
- 4 categorías de cue: media cues (multimedia), action cues (trigger/alteran otras: stop-all, seek, volume/fade), integration cues (protocolos externos), misc
- Dos layouts: List (teatro, secuencial) y Cart (botonera tipo soundboard; sin "next action")
- Fuente: https://linux-show-player-users.readthedocs.io/en/latest/cues/index.html
- Qué subconjunto de QLab usa la gente realmente (80/20): `[PENDIENTE: sin fuente verificable; resolver con uso real o feedback de usuarios]`

## B. Vídeo e imagen en OBS

- **Mecanismo confirmado:** Downstream Keyer (Exeldro) superpone escenas sobre el programa usando canales de salida: canal 0 = vídeo principal, canales 7+ = un keyer por canal. Un source de vídeo en canal alto se dibuja encima del programa — mismo mecanismo que el audio del canal 63 de obs-soundboard (investigación 1, punto 4)
- Downstream Keyer además: soporte OBS 32, canvas support, vendor requests vía obs-websocket (añadir/quitar keyers), y "Output Source" que reinyecta el programa como source
- Equivalente al "stage" de QLab: un video cue de spectra puede renderizarse como source/escena propia en canal alto, con geometría vía transform del source
- Aitum Vertical Canvas demuestra que un plugin puede crear canvas/outputs propios — opción avanzada, no necesaria para v0
- Fuentes: https://github.com/exeldro/obs-downstream-keyer, https://obsproject.com/forum/resources/downstream-keyer.1254/

## G. Mercado

- **No existe un QLab para OBS.** Búsquedas en GitHub (`qlab obs`, `obs cue`, `obs cuelist`, `obs-cue-stack`): cero repositorios
- "OBS Cue Stack", citado en un listicle web, no es verificable en GitHub ni en el foro de OBS — descartado como contenido spam
- Adyacentes, ninguno compite:
  - OBS Scene Queue (sampie777): app Java externa, solo cola de escenas
  - media-cue.lua (Exeldro): script Lua mínimo
  - OSC-for-OBS (jshea2): bridge externo OSC ↔ obs-websocket
- Señal de demanda: petición "Cues List Interface - QLab" en ideas.obsproject.com, octubre 2025, sin implementar — https://ideas.obsproject.com/posts/3026/cues-list-interface-qlab

## Implicaciones para el diseño (contra investigación 1)

- El par audio (canal 63, obs-soundboard) + vídeo (canales 7+, Downstream Keyer) cubre media cues completas sin tocar las escenas del usuario
- El modelo de dominio a diseñar en el brainstorming tiene vocabulario cerrado: cue, target, pre/post-wait, continue mode, group, fade cue, playhead/GO, arm/broken
- Cart layout (LiSP) ≈ generalización del panel de audio ya construido en el proyecto anterior; List layout es lo nuevo
- Hueco de mercado libre y con demanda registrada

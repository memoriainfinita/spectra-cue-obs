# Qué es Spectra

Spectra convierte OBS en un sistema de control de espectáculos al estilo de QLab: en
lugar de cambiar de escena a mano, preparas una lista de **cues** y las disparas en
orden durante la función. Funciona entero dentro de OBS, como un panel más: sin otra
aplicación y sin puente websocket externo.

![OBS con el panel de Spectra Cue junto a la vista previa: barra de transporte, lista de cues, botones de acción y una línea de tiempo](../../images/es/obs-window.png)

## Conceptos básicos

- **Show**: el documento que preparas y guardas (un archivo `.spectra` en su propia
  carpeta, que también contiene los medios importados). Todo lo demás vive dentro de
  un show.
- **Cue**: una acción del show. Cada cue tiene un **número** único, un nombre y un
  **tipo** que decide lo que hace. Lleva sus tiempos (pre-espera, duración,
  post-espera), un modo de continuación y los ajustes propios de su tipo, en el
  inspector.
- **Lista de cues**: una lista ordenada de cues que recorres con GO. Un show puede
  tener varias listas; solo una está activa.
- **Bus**: un destino de mezcla de audio. Las cues de audio (y las de vídeo con
  sonido) suenan en un bus; los buses tienen nivel, silencio y balance I/D. Todo show
  tiene un bus por defecto.
- **Set de botones**: una rejilla de **botones de acción** para disparar cues fuera de
  orden, con un clic o una tecla. Un show puede tener varios sets.

## Tipos de cue

| Tipo | Qué hace |
|------|----------|
| **Audio** | Reproduce un archivo de sonido en un bus, con fundidos, bucle y automatización de volumen y panorama. |
| **Vídeo** | Reproduce vídeo en la salida de programa, con geometría y deformación por esquinas. |
| **Imagen** | Muestra una imagen fija sobre el programa. |
| **Control** | Actúa sobre otra cue: la funde, inicia, para, pausa, reanuda o la deja salir de su bucle. No lleva medios propios. |
| **Grupo** | Contiene cues hijas y las dispara juntas, como línea de tiempo o como lista de reproducción. |
| **OBS** | Maneja el propio OBS: escena, visibilidad de fuentes, silencio, filtros, transición, grabación, emisión y atajos. |
| **OSC** | Envía un mensaje OSC a un destino con nombre. |
| **MIDI** | Envía mensajes MIDI a un puerto de salida con nombre. |
| **HTTP** | Envía una petición HTTP a un destino con nombre. |

## Cómo se trabaja

1. Abre un show o empieza uno.
2. Añade cues, fija su destino y sus tiempos en el inspector y ordénalas en listas (y,
   si quieres, en rejillas de botones).
3. Lleva el show en directo: **GO** dispara la cue en espera y avanza; **PANIC** lo
   funde todo hasta callarlo. También puedes disparar cualquier cue directamente, desde
   un botón de acción o desde un control MIDI u OSC asignado.

Las páginas siguientes recorren la interfaz y cada uno de estos pasos.

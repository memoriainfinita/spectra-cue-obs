# Shows de ejemplo

[English](README.md) · **Español**

Dos shows para probar Spectra a mano, cada uno en inglés y en español. Ábrelos con el
botón **Abrir** del panel.

| Archivo | Qué es |
|---------|--------|
| `01-recorrido.spectra` (en inglés, `01-tour.spectra`) | Un recorrido guiado. El nombre de cada cue dice qué hacer y qué esperar; pulsa GO desde el principio y ve bajando. Todo funciona sin nada más que OBS. |
| `02-integraciones.spectra` (en inglés, `02-integrations.spectra`) | Las cues que hablan con otra cosa. Necesitan que esa otra cosa esté en marcha. |

Empieza por el recorrido.

## Qué necesita `02-integraciones.spectra`

Cada cue es válida exista o no el otro extremo, así que ninguna sale como rota: sin nadie
que la reciba, se dispara al vacío. Por eso están en un show aparte: en el recorrido
tienes que poder distinguir, mirando y escuchando, si algo funciona o falta.

| Cue | Necesita | Si no está |
|-----|----------|------------|
| 1, OSC | Un receptor en UDP `127.0.0.1:9000` | El mensaje se pierde, sin error |
| 2, HTTP | Un servidor en `http://127.0.0.1:8080` que acepte `POST /example` | La petición falla poco después y sale como error de la cue |
| 3, MIDI | Un puerto virtual llamado `loopMIDI Port` | No se encuentra el destino y la cue da un error |
| 4, OBS | Una escena llamada `Spectra Example` | No cambia de escena |

El disparador de entrada y el feedback de ese show también esperan `loopMIDI Port`.

En un Mac:

- Spectra escucha OSC en el 9000, y otro programa del mismo Mac no puede abrir ese puerto
  mientras OBS está abierto. Para la primera cue, cambia el puerto de su destino en
  **Ajustes → OSC**, o el de Spectra en **Ajustes → Red**.
- El sistema trae un puerto MIDI virtual, el **IAC Driver**, que se activa en
  **Configuración de Audio MIDI → Ventana → Mostrar estudio MIDI**. Escribe su nombre
  exacto, por ejemplo `IAC Driver Bus 1`, en **Ajustes → MIDI**, y elígelo también en el
  disparador y en el feedback.

## Tres cosas que conviene saber

- **Abrir un show deja archivos a su lado:** un autoguardado, y un `.bak` con el contenido
  anterior cada vez que guardas. La próxima vez que lo abras, puede preguntarte «Hay un
  autoguardado de este show más reciente. ¿Restaurarlo?»; con **Abrir el show guardado** el
  archivo queda como estaba, y al guardar desaparece el autoguardado.
- **Guardar cambia el archivo de ejemplo.** Si solo estabas probando, no guardes.
- **Abrir el recorrido crea fuentes en tu colección de escenas de OBS**, una por bus:
  `Spectra Bus: Main`, `Spectra Bus: FX` y `Spectra Bus: Monitor`.

Los archivos se generan, no se editan a mano. Cómo rehacerlos está en el
[`README.md`](README.md#regenerating) en inglés.

# Control externo (MIDI / OSC / HTTP)

Spectra **recibe** control externo (dispara cues desde una superficie MIDI u OSC), lo
**envía** (maneja otros equipos con cues OSC, MIDI y HTTP) y puede **iluminar** una
superficie de control según el estado del show.

Para manejar Spectra por HTTP desde un script u otra herramienta, consulta
[`control-api.md`](../../control-api.md) (en inglés).

## Recibir: disparadores (Ajustes → Control)

![Ajustes, Control: dos notas MIDI y una dirección OSC asignadas a GO, a una cue y a PANIC](../../images/es/settings-control.png)

**Ajustes → Control** contiene los **disparadores**: cada uno une un mensaje entrante (el
**origen**) con una **acción**. **Añadir disparador** crea uno.

**Origen**: elige la clase y escríbelo, o deja que **Aprender** lo rellene:

- Clases: Nota MIDI, CC MIDI, Programa MIDI u OSC.
- **Aprender** es el botón que muestra el nombre del origen. Púlsalo y se queda a la
  escucha («Escuchando…») hasta que llega el siguiente mensaje, que captura; púlsalo otra
  vez para cancelar. Mientras escucha, los mensajes que llegan no disparan nada. También
  se detiene al salir de la sección, y por sí solo en unos segundos si se cierra el panel.
- A mano: **Canal** (1–16) y **Nota / nº de CC** (0–127) para MIDI, o una **/dirección**
  para OSC.

**Acción**: lo que hace el origen.

| Acción | Opciones |
|--------|----------|
| **Transporte** | GO, PANIC, Pausa, Reanudar, Siguiente, Anterior. |
| **Cue** | La cue, elegida de la lista, y el modo: **Disparar** o **En espera** (solo la selecciona). |
| **Botón de acción** | Una celda de la rejilla: página, fila y columna, contadas desde 0. |
| **Comando** | El nombre de un comando de control y sus argumentos en JSON (avanzado; ver la API de control). |

Cada disparador tiene una casilla **Activo**, y varios pueden compartir el mismo origen.

Si otro programa ya ocupa el puerto de entrada OSC cuando arranca OBS, Spectra no puede
escuchar en él, y **Ajustes → Control** lo dice encima de los disparadores, con el número
del puerto. Ningún disparador OSC funcionará hasta que liberes ese puerto (o lo cambies,
ver [Puertos](#puertos)) y reinicies OBS. La entrada MIDI no se ve afectada.

## Enviar: destinos con nombre

Las cues de salida (OSC, MIDI y HTTP) envían a **destinos con nombre** que configuras una
vez y reutilizas:

- **Ajustes → OSC**: **Nombre**, **Host (IP)** y **Puerto**.
- **Ajustes → MIDI**: **Nombre** y **Puerto de salida** (escríbelo, o elige entre los
  detectados que se sugieren). Windows puede añadir al nombre un número
  (`loopMIDI Port 1`) que cambia al conectar otra cosa; Spectra no lo tiene en cuenta, así
  que basta con el nombre. Con dos dispositivos idénticos no adivina: escribe el nombre
  completo del que quieres. En un Mac el nombre tiene que coincidir entero, con su número
  final: `IAC Driver Bus 1` e `IAC Driver Bus 2` son dos puertos.
- **Ajustes → HTTP**: **Nombre**, **URL base** y cabeceras por defecto (las de la cue se
  combinan con estas y mandan).

![Ajustes, OSC: un destino con su nombre, dirección y puerto](../../images/es/settings-osc.png)

Después la cue elige un destino y completa el mensaje. Ver
[Los tipos de cue a fondo](05-cue-types.md).

## Feedback (iluminar una superficie)

**Ajustes → Feedback** lleva el **estado** del show a una **salida** MIDI, para que los LED
de un controlador sigan lo que hace Spectra.

![Ajustes, Feedback: una cue unida a una nota MIDI](../../images/es/settings-feedback.png)

- **Estado**: una **cue**, un **botón de acción** (página, fila y columna, contadas desde
  0) o el **transporte** (en pausa / en marcha).
- **Salida**: un **destino** MIDI, el **tipo** de mensaje (nota on o CC), el **canal**
  (1–16), el **número** (0–127) y los valores de **encendido** y **apagado** que se envían
  según el estado esté activo o no (0–127).

Si el dispositivo del destino no está conectado, la primera vez que tendría que cambiar
una luz sale un error en el **Registro**, con el nombre del destino y su puerto. Es uno
por dispositivo, no por feedback, así que una superficie que no has llevado a la sala no
llena el Registro durante la función. Al conectarla, los LED se ponen al día solos; si
vuelve a desaparecer, se avisa otra vez.

## Puertos

- El **puerto** de red del panel (para la interfaz y el control por HTTP) se fija en
  **Ajustes → Red**, en el bloque **Aplicación**; reinicia OBS para aplicarlo.
- El **puerto de entrada OSC**, donde se recibe el OSC, se fija en el mismo sitio, desde el
  panel dentro de OBS; reinicia OBS para aplicarlo.

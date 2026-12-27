# Solución de problemas

Hay dos sitios que dicen qué ha fallado: la pestaña **Registro** de la barra lateral, para
el show, y el registro de OBS (**Ayuda → Archivos de registro**), para el propio plugin.
Las líneas de Spectra empiezan por `spectra:`.

## Spectra Cue no aparece en el menú Paneles

OBS no ha cargado el plugin.

- **OBS anterior a la 32.1.1.** El registro de OBS dice `LoadLibrary failed` con `(126)`
  para `spectra-cue-obs.dll`. Actualiza OBS.
- **En un Mac, copiado a mano desde el zip**, el plugin conserva la marca que macOS pone a
  las descargas y no se carga. `INSTALL.txt` trae la orden que la quita.
- **Instalado para otro OBS.** Un OBS portable solo lee su propia carpeta, y uno instalado
  no lee la de un portable. Ejecuta otra vez el instalador y elige la otra opción.
- **OBS arrancó en modo seguro**, que deja fuera los plugins de terceros. Reinícialo en
  modo normal.

## OBS se cuelga al arrancar

Puede que haya dos copias de Spectra. OBS carga todas las carpetas que encuentra en
`C:\ProgramData\obs-studio\plugins`, se llamen como se llamen, así que una copia vieja
renombrada junto a la nueva también se carga. En un Mac la carpeta es
`~/Library/Application Support/obs-studio/plugins`. Saca la vieja de `plugins` por completo.

## En un Mac, el panel se para al abrir un show

Busca un aviso de macOS, quizá detrás de otra ventana: pregunta si OBS puede leer la
carpeta donde está el show, y el panel espera la respuesta. Si ya dijiste que no,
permítelo en **Ajustes del Sistema → Privacidad y seguridad → Archivos y carpetas** y
reinicia OBS.

## Una cue se reproduce y no oigo nada

- Probablemente el bus no está monitorizado: llega a la grabación y a la emisión, pero no a
  los altavoces. Ver
  [Oír el show en este equipo](06-audio-and-buses.md#oír-el-show-en-este-equipo).
- Si lo está, comprueba el **Dispositivo de monitorización de audio** de OBS, en **Ajustes →
  Audio → Avanzado**.
- Comprueba los **Envíos** y el **Volumen** de la cue, y el nivel, la **M** y las pistas del
  bus.

## Una cue sale marcada como rota

No puede reproducirse tal como está. Lo habitual es que el archivo ya no esté en su sitio,
que una cue de control no tenga destino o que un envío vaya a un bus que se quitó. Se
arregla en el inspector. Para los archivos que han cambiado de sitio, ver
[Volver a enlazar](10-files-and-recovery.md#volver-a-enlazar).

## Una cue no hace nada al pulsar GO

Mira la columna de estado: una cue **desarmada** no se dispara. Si no es eso, el
**Registro** dice el motivo. En una cue de OBS suele ser una escena o una fuente que se
renombró después de elegirla.

## El MIDI no llega o no sale

- **Al enviar:** el error nombra el destino. Compara su **Puerto de salida** con los que
  Spectra sugiere en **Ajustes → MIDI**. Con dos dispositivos idénticos hace falta el nombre
  completo.
- **Al recibir:** usa **Aprender** en **Ajustes → Control** y envía el mensaje. Si lo
  captura, revisa la acción. Si no, comprueba que el dispositivo está conectado y que
  ningún otro programa lo está usando: muchos controladores MIDI de Windows solo admiten un
  programa a la vez.

## En un Mac, una cue OSC o HTTP da error

Si el error es **Unable to send a message** o **Host unreachable**, y el otro equipo está
encendido y en la misma red, puede que OBS no tenga permiso para la red local. Dáselo en
**Ajustes del Sistema → Privacidad y seguridad → Red local**.

## El OSC no llega

- **Ajustes → Control** avisa si otro programa ocupa el puerto de entrada OSC. Libéralo, o
  cámbialo en **Ajustes → Red**, y reinicia OBS.
- Comprueba que quien envía usa la dirección de este equipo y ese puerto, 9000 por defecto,
  por UDP.
- En un Mac, un programa del mismo equipo no puede escuchar en el 9000 mientras lo hace
  Spectra. Pon otro puerto a uno de los dos.
- El firewall de Windows puede estar bloqueando OBS en esta red.

## Otro dispositivo no puede abrir el panel

- Usa la dirección de **Ajustes → Red**. Si no responde, prueba las de **Otras direcciones
  de este equipo**.
- Los dos tienen que estar en la misma red. Las wifis de invitados suelen aislar los
  dispositivos entre sí.
- El firewall de Windows puede estar bloqueando OBS en esta red.
- Si el puerto estaba ocupado cuando arrancó OBS, Spectra usa otro durante esa sesión. El
  registro de OBS da la dirección, en la línea `spectra: panel on`. Elige un **Puerto** libre
  y reinicia OBS.

## El panel dice «Esta pestaña es de una sesión anterior»

OBS se ha reiniciado. Pulsa **Recargar**.

## Un plugin deja el panel inutilizable

Ábrelo en [modo seguro](11-plugins.md#modo-seguro) y desactiva el plugin.

## Avisar de un problema

Abre una [incidencia](https://github.com/memoriainfinita/spectra-cue-obs/issues) con la
versión de OBS, qué hiciste, qué esperabas y qué pasó. El registro de OBS ayuda; léelo
antes de adjuntarlo, porque contiene rutas de archivos y direcciones de red.

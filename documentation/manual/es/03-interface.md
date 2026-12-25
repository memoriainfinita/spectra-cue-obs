# La interfaz

El panel de Spectra se divide en una barra de transporte, la lista de cues y tres
paneles que puedes mostrar, ocultar y cambiar de tamaño.

![Un show en marcha: el progreso en la lista de cues y en Cues activas](../../images/es/playing.png)

## Barra de transporte

Arriba, de lado a lado: **GO**, **PANIC**, **Pausa** / **Reanudar**, los botones del show
(**Nuevo**, **Abrir**, **Guardar**, **Guardar como**) y **Ajustes**. También tiene los
botones que muestran u ocultan los paneles (**Barra lateral**, **Botones** y **Panel
inferior**), para que quites de en medio lo que no uses.

**Abrir**, **Guardar** y **Guardar como** solo funcionan en el panel dentro de OBS,
porque abren ventanas de archivos en el equipo donde está OBS. En un panel abierto por
la red salen desactivados y lo explican. **Nuevo** funciona desde cualquier sitio.

## Lista de cues

El centro del panel es la lista de cues activa, con una fila por cue. Columnas:

| Columna | Significado |
|---------|-------------|
| *(estado)* | Una columna estrecha a la izquierda con el estado de la cue en directo. Ver más abajo. |
| *(icono)* | El icono del tipo de cue. |
| **#** | Número de la cue (único en el show). |
| **Nombre** | Nombre de la cue. |
| **Pre** | Pre-espera antes de que la cue actúe. |
| **Duración** | La duración de la cue. |
| **Post** | Post-espera después de la cue. |
| **Siguiente** | Modo de continuación: cómo enlaza con la siguiente. |
| **Destino** | A qué apunta la cue (un archivo, otra cue, etc.). |
| *(acciones)* | Reproducir / Pausa y Parar para esa fila. Ver más abajo. |

### Acciones de la fila

La última columna tiene **Reproducir** (**Pausa** mientras la cue está en marcha) y
**Parar** para esa cue, sin mover el cabezal ni disparar nada más. Siempre están a la
vista, atenuadas, y se iluminan al señalarlas o al llegar a ellas con el teclado. Parar
está desactivado mientras la cue no suena.

### Barra de herramientas

Encima de la lista, de izquierda a derecha: la **paleta**, con un icono por tipo de cue
(haz clic en uno para añadir una cue, o arrástralo a su sitio); **Eliminar**; **↑** /
**↓** para mover la cue; **→** / **←** para meterla en un grupo o sacarla;
**Renumerar**; **Deshacer** y **Rehacer**.

### El color de la fila y la columna de estado

El fondo de la fila es **tuyo**: muestra el color de la cue (ver
[Trabajar con cues](04-working-with-cues.md)) y nada más. Todo lo que la cue está
*haciendo* va en la columna de estado, así que una fila de color nunca se confunde con
un estado:

| Marca | Significado |
|-------|-------------|
| Puntero del cabezal | Es la cue en espera, la que disparará el próximo GO. La fila lleva además un contorno. |
| En marcha / en pausa | La cue tiene instancias activas, sonando o en pausa. |
| Rota | La cue no puede reproducirse tal como está (por ejemplo, falta el archivo). |
| Desarmada | La cue está puesta para no dispararse. |

El color del texto se elige solo según el contraste con la fila, así que se lee igual
con un color claro que con uno oscuro.

## Barra lateral

Un panel que se puede ocultar (botón **Barra lateral**) con tres pestañas:

- **Listas y sets**: gestiona las **listas de cues** y los **sets de botones**. Aquí se
  crean, renombran, reordenan y quitan, y se elige cuál está activo.
- **Cues activas**: todo lo que está sonando, con **Pausar todo**, **Reanudar todo** y
  **Parar todo**.
- **Registro**: los últimos sucesos del show, del más reciente al más antiguo: cues que
  empiezan y paran, cambios de la cue en espera, cambios del transporte y errores, cada
  uno con su hora de llegada. Los errores van resaltados. Guarda los últimos 200, solo
  en el panel (no se escribe nada en disco), y se vacía con **Vaciar** o al recargar el
  panel. El avance de la reproducción no se anota, para que una cue sonando no lo
  inunde.

## Panel de botones de acción

Una rejilla que se puede ocultar (botón **Botones**) para disparar cues fuera de orden
con un clic o una tecla. Se explica en [Botones de acción](08-action-buttons.md).

## Panel inferior

Un panel que se puede ocultar (botón **Panel inferior**) con editores en pestañas. Aquí
todo trata de **la cue seleccionada**; lo que pertenece al show entero está en los
ajustes, más abajo. La mayoría de las pestañas dependen de la cue: solo salen cuando la
seleccionada las admite.

| Pestaña | Muestra | Disponible cuando |
|---------|---------|-------------------|
| **Inspector** | Todos los ajustes de la cue seleccionada. | Siempre. |
| **Línea de tiempo** | Las cues hijas de un grupo en una línea de tiempo. | La cue seleccionada es un grupo en modo **Línea de tiempo**, o está dentro de uno. |
| **Forma de onda** | El editor del clip de audio (entrada y salida, bucle, fundidos, automatización). | La cue seleccionada es de **audio** o de **vídeo**. |
| **Deformar** | El editor de esquinas. | La cue seleccionada es de **vídeo** o de **imagen**. |

Si una de esas pestañas no tiene nada que mostrar (una línea de tiempo sin grupo, una
forma de onda sin archivo), el panel vuelve al Inspector.

## Ajustes

**Ajustes**, en la barra de transporte, abre un diálogo donde se definen los objetos
globales del show. Está dividido en dos bloques, porque se guardan en sitios distintos:

![Ajustes, General: fundido de PANIC, intervalo de autoguardado y monitorización por defecto](../../images/es/settings-general.png)

| Bloque | Secciones | Se guarda en |
|--------|-----------|--------------|
| **Show** | **Buses**, **OSC**, **HTTP**, **MIDI**, **Feedback**, **Control** | El archivo `.spectra` del show. |
| **Aplicación** | **General**, **Red**, **Plugins** | Esta instalación de OBS, no el show. |

Lo que los separa es **el alcance, no el tema**: en el diálogo *defines* un objeto global
(un bus, un destino OSC, MIDI o HTTP con nombre, un disparador, un feedback), y en el
inspector una cue lo *usa* (a qué buses envía, a qué destino apunta).

**General** contiene la duración del fundido de PANIC, cada cuánto se autoguarda el show
y la monitorización de los buses que no definen la suya. Las tres se aplican al momento
y solo se pueden cambiar desde el panel dentro de OBS.

**Plugins** enumera lo que hay instalado, con un interruptor para cada uno; ver
[Plugins](11-plugins.md). Igual que Red, pertenece al equipo, así que en un panel abierto
por la red sus controles salen desactivados.

Escape cierra el diálogo y devuelve el foco al botón que lo abrió. Mientras hay un
diálogo abierto los atajos globales no actúan, así que Espacio no disparará un GO por
accidente.

## Distribución

Los tres paneles recuerdan entre sesiones su tamaño y si estaban ocultos. Arrastra sus
bordes para cambiarlos de tamaño, y usa los botones de la barra de transporte para
ocultarlos o mostrarlos.

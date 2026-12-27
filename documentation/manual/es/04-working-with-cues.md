# Trabajar con cues

## Añadir, seleccionar y eliminar

- La **paleta**, a la izquierda de la barra de herramientas, tiene un icono por tipo de
  cue. Haz clic en uno para añadir una cue de ese tipo al final de la lista activa, o
  arrástralo a la lista para colocarla. Las cues nuevas reciben el siguiente número
  libre.
- Al seleccionar una cue, el **cabezal** va a ella; el inspector y las demás pestañas
  siguen a la selección.
- **Eliminar** quita la cue seleccionada. Si está sonando, Spectra pregunta antes.
- **Renumerar** renumera la lista desde un número de **Inicio** y con un **Paso**.
- **Deshacer** / **Rehacer** cubren todos los cambios (añadir, eliminar, editar, mover y
  renumerar, y también los de buses, botones y destinos).

## Seleccionar varias cues

| Gesto | Efecto |
|-------|--------|
| **Clic** | Selecciona una cue y lleva el cabezal a ella. |
| **Ctrl+clic** | Añade una cue a la selección o la quita. La selección nunca queda vacía. |
| **Mayús+clic** | Selecciona el tramo entre el ancla y la cue pulsada, en el orden de la lista. |
| **Mayús+↑ / ↓** | Amplía o reduce el tramo de fila en fila. |
| **Ctrl+A** | Selecciona todas las cues de la lista activa. |

El **ancla** es la cue donde está el cabezal. No se mueve mientras marcas un tramo, así
que otro clic con Mayús lo vuelve a trazar desde el mismo extremo.

**Eliminar** y arrastrar actúan sobre toda la selección: arrastrar una fila seleccionada
mueve el bloque, y arrastrar una que *no* lo está reduce la selección a esa fila y mueve
solo esa. Al eliminar, pregunta antes si alguna está sonando.

Al disparar una cue con **GO**, la selección se reduce a la cue disparada. Que otra
persona seleccione una cue en otro panel no la cambia: tu selección es tuya.

La selección dura mientras el panel esté abierto. Al recargarlo se pierde, igual que el
zoom y la pestaña abierta.

## Editar en la lista

**#**, **Nombre**, **Pre**, **Duración**, **Post** y **Siguiente** se editan en la propia
lista: haz **doble clic** en la celda. Las celdas editables muestran un cursor de texto y
un subrayado de puntos al pasar por encima. Intro confirma y Escape cancela.

Todo lo demás se edita en el inspector.

## Agrupar

Usa **→** (meter en el grupo) y **←** (sacar del grupo) en la barra de herramientas para
anidar cues, o arrástralas al grupo. Una cue de tipo **grupo** contiene cues hijas y las
dispara según su **Modo de grupo** (ver [Los tipos de cue a fondo](05-cue-types.md)).

## El inspector

![El inspector de una cue de audio, con las secciones Identidad, Audio, Tiempos y Comportamiento](../../images/es/inspector.png)

Selecciona una cue y abre la pestaña **Inspector**. Los campos se agrupan en secciones
plegables, en este orden:

| Sección | Contiene |
|---------|----------|
| **Identidad** | Número, Nombre, Notas, Color. |
| *‹tipo›* | Los ajustes propios del tipo de cue, con su nombre. Los grupos no la tienen. Los campos de terceros o desconocidos se muestran como solo lectura en lugar de ocultarse. |
| **Tiempos** | Pre-espera, Duración, Post-espera, Fundido de entrada y de salida, y sus curvas. |
| **Comportamiento** | Continuar, Redisparo, Armada, Grupo de corte y, en los grupos, el Modo de grupo y las opciones de la lista de reproducción. Plegada por defecto: son campos que se fijan una vez. |
| **Botones** | Solo al inspeccionar un **botón de acción**: si es una **Referencia** o un botón con cue **Propia**, su **Tecla** y un control para quitarlo. |

Cada sección recuerda entre sesiones si la dejaste abierta o plegada.

## Editar varias cues a la vez

Con más de una cue seleccionada, la cabecera del inspector dice cuántas son en lugar de
nombrar una, y editar un campo lo aplica a **todas en un solo paso de deshacer**.

Un campo en el que las cues no coinciden muestra una raya (**—**) en lugar de un valor:
una casilla queda en estado indeterminado, un desplegable muestra la raya en lugar de una
opción, y los editores compuestos (Envíos, argumentos OSC, cabeceras HTTP, mensajes MIDI)
la llevan en su etiqueta. Al fijar cualquiera de ellos, tu valor se escribe en todas las
cues seleccionadas.

Dos campos se quedan en el ancla a propósito:

- **Número**, porque es único en el show.
- **Nombre**, porque casi nunca se quiere llamar igual a un bloque entero.

La **sección del tipo** solo aparece si todas las cues seleccionadas son del mismo tipo,
porque sus campos son de ese tipo. Con una selección mezclada, el inspector lo dice en
lugar de mostrar los campos de una de ellas.

Cambiar un ajuste del tipo **no** altera los demás: poner el mismo volumen a cinco cues
de audio deja a cada una su archivo y su punto de entrada.

### Dos límites que conviene conocer

- **Un campo con raya no se puede vaciar en toda la selección.** Si no lo tocas, no se
  escribe nada, y eso evita que un clic perdido borre el valor de todas las cues; pero
  también significa que no hay forma de escribir «nada» en él. Para vaciar un valor,
  hazlo cue a cue.
- **Un fader con valores mezclados se coloca en la posición del ancla**, porque un
  deslizador no puede quedarse en blanco. La raya aparece en su lectura en dB. Al
  moverlo, ese nivel se aplica a toda la selección.

## Copiar cues

| Tecla | Qué hace |
|-------|----------|
| **Ctrl+C** | Copia la selección al portapapeles del panel. |
| **Ctrl+X** | La copia y elimina las originales. |
| **Ctrl+V** | Pega después de la selección, en su mismo nivel; al final de la lista si no hay nada seleccionado. |
| **Ctrl+D** | Duplica la selección en el sitio. **No** toca el portapapeles. |

Cada una es un solo paso de deshacer, por muchas cues que mueva.

**El portapapeles es de este panel**, no del show: dos paneles son dos operadores, y con
un portapapeles compartido se pisarían en plena función. Sobrevive al abrir otro show,
así que puedes llevar un bloque de uno a otro. No sobrevive a recargar el panel.

Al copiar un **grupo** van también sus hijas. Las cues pegadas reciben números nuevos, a
partir del más alto del show; las hijas de un grupo pegado se numeran a partir de su
nuevo padre. Usa **Renumerar** después si quieres que el bloque encaje en una numeración
concreta.

### Qué pasa con las referencias

Una cue puede apuntar a otras cosas: un fundido apunta a otra cue, una de audio envía a
buses, una de OSC, MIDI o HTTP nombra un destino. Al pegar:

- Si la referencia apunta a algo **dentro del bloque copiado**, sigue a la copia. Un
  fundido copiado junto con la cue que funde fundirá la copia nueva, no la original.
- Si apunta **fuera** y aquello sigue existiendo, se conserva.
- Los buses y los destinos se buscan también **por nombre**, y eso es lo que permite
  pegar en otro show: el bus llamado *FX* de allí es otro bus, pero es el que querías.
- Si no hay coincidencia, un envío pasa al **bus por defecto**, y una cue de destino o un
  destino quedan **vacíos** y la cue se marca como rota, para que lo veas y lo arregles.
  El panel dice cuántas referencias no ha podido conservar.

Los disparadores, el feedback y las asignaciones de botones de acción no viajan con la
cue copiada: se copia la cue, no sus conexiones con el exterior.

Si cortas una cue que está sonando, Spectra pregunta antes. Si cancelas, el portapapeles
queda cargado: la copia se hizo; la eliminación, no.

## Campos de identidad

| Campo | Notas |
|-------|-------|
| **Número** | Único en el show. |
| **Nombre** | Texto libre. |
| **Notas** | Texto libre. |
| **Color** | Una paleta de seis colores, más **Ninguno** y un selector **Personalizado** para cualquier otro. El color llena toda la fila de la lista, para que un bloque de cues se vea como un bloque. Al dar color a un **grupo** se colorean el grupo y todas sus hijas, y un solo Deshacer las devuelve a como estaban. |

## Campos de tiempos

| Campo | Notas |
|-------|-------|
| **Pre-espera (ms)** | Retardo antes de que la cue actúe. |
| **Duración (ms)** | La duración de la cue; si se deja vacía, usa su duración natural. En las cues de audio y vídeo fija la **Salida del medio**; con **Bucle** activado, es lo que dura una pasada. |
| **Post-espera (ms)** | Retardo después de la cue, antes de que Auto-continuar dispare la siguiente. |
| **Fundido de entrada** / **Fundido de salida** | Tiempos de fundido; al ponerlos aparece un selector de **curva**. No salen en los grupos ni en las cues de control. |

## Campos de comportamiento

| Campo | Notas |
|-------|-------|
| **Continuar** | Cómo enlaza la cue con la siguiente (ver más abajo). |
| **Redisparo** | Qué pasa al disparar de nuevo una cue en marcha: **Reiniciar**, **Nueva instancia** o **Ignorar**. |
| **Armada** | Sin marcar = **desarmada**: la cue no se dispara. Por defecto están armadas. |
| **Grupo de corte** | Un desplegable: **Ninguno**, cualquier grupo de corte que ya se use en el show, o **Grupo nuevo**. Disparar una cue para las demás cues activas del mismo grupo de corte, cada una con su propio fundido de salida. |
| **Modo de grupo** | Solo en grupos (ver más abajo). |

### Escribir tiempos

Los campos de tiempo aceptan `1:23.5` (m:s), `5.25s` (segundos) o un número solo, en
milisegundos, y lo muestran en el formato legible. Vaciar la Duración la deja indefinida
(la duración natural).

### Curvas de fundido

Cuando hay un tiempo de fundido, su curva puede ser **Lineal**, **Suave al inicio**,
**Suave al final** o **Curva en S**.

### Modos de continuación

| Modo | Efecto |
|------|--------|
| **No continuar** | La cue no enlaza; el próximo GO dispara la siguiente. |
| **Auto-continuar** | Dispara la siguiente tras la post-espera de esta. |
| **Auto-seguir** | Dispara la siguiente cuando esta termina. |

### Campos de grupo

En una cue de grupo, **Modo de grupo** permite elegir **Línea de tiempo**, **Iniciar la
primera y entrar**, **Iniciar la primera y salir** o **Lista de reproducción**. Esta
última añade las opciones **Repetir** y **Aleatorio**. Los modos se describen en
[Los tipos de cue a fondo](05-cue-types.md).

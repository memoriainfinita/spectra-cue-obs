# Los tipos de cue a fondo

Cada tipo de cue añade su propia sección al inspector, además de los campos comunes de
[Trabajar con cues](04-working-with-cues.md). Estos son los campos de cada tipo.

## Audio

Reproduce un archivo de sonido en uno o más buses.

| Campo | Notas |
|-------|-------|
| **Archivo de audio** | `.wav .mp3 .flac .ogg .m4a`. Examinar importa el archivo a la carpeta del show. |
| **Envíos** | Uno o más buses, cada uno con su nivel (fader en dB). |
| **Volumen** | Nivel general (fader en dB; llega como máximo a la ganancia unidad, así que no amplifica de más). |
| **Bucle** | Desactivado, **Repeticiones** fija cuántas veces suena (≥ 1). Activado, **Vueltas del bucle** fija el número de vueltas (0 = sin fin). |
| **Velocidad (1 = normal; cambia el tono)** | Velocidad de reproducción, de 0.1 a 2.0. Al cambiarla cambia el tono. |
| **Entrada del medio (ms)** | Punto de entrada dentro del archivo. |
| **Salida del medio (ms)** | Punto de salida dentro del archivo. Fijar la **Duración** lo mueve (entrada + duración × velocidad); vaciar cualquiera de los dos reproduce hasta el final del archivo. |

La pestaña **Forma de onda** es el editor del clip de audio de esta cue. Ver
[El editor de forma de onda](#el-editor-de-forma-de-onda).

## Vídeo

Reproduce vídeo en la salida de programa. Tiene todos los campos de audio anteriores
(filtros de archivo: `.mp4 .mkv .mov .webm`), más la geometría en pantalla:

| Campo | Notas |
|-------|-------|
| **X (px)** / **Y (px)** | Desplazamiento desde el anclaje. |
| **Escala (x)** | Factor de escala. |
| **Rotación (grados)** | Rotación. |
| **Opacidad (0-1)** | Opacidad. |
| **Anclaje** | El punto de la salida desde el que se coloca: uno de nueve, de **Arriba izquierda** a **Abajo derecha**. Por defecto, **Centro**. |
| **Modo de relleno** | **Ajustar** (se ve entero), **Rellenar** (cubre la salida, recortando) o **Estirar** (no respeta las proporciones). |

Un fundido en una cue de vídeo lleva **la opacidad y el volumen juntos** desde cero. Se le
aplican tanto la pestaña **Forma de onda** (audio) como la pestaña **Deformar** (esquinas).

Con **Entrada del medio**, algunos vídeos empiezan un poco antes de lo pedido. OBS salta al
fotograma clave anterior a ese punto, y en un vídeo con pocos fotogramas clave están muy
separados. Si el comienzo tiene que ser exacto, exporta el vídeo con más fotogramas clave, o
ya recortado.

## Imagen

Muestra una imagen fija sobre el programa. Usa los mismos campos de geometría que el
vídeo (filtros de archivo: `.png .jpg .jpeg .bmp .gif .webp`); no tiene audio, así que no
hay campos de envíos, volumen ni bucle. El tiempo en pantalla lo fija la **Duración** de
la cue, y los fundidos actúan sobre la opacidad. Se le aplica la pestaña **Deformar**.

## Control

Actúa sobre otra cue en lugar de reproducir un medio propio.

| Campo | Aparece cuando | Notas |
|-------|----------------|-------|
| **Cue de destino** | siempre | La cue sobre la que actúa. |
| **Acción** | siempre | **Fundido**, **Iniciar**, **Parar**, **Pausar**, **Reanudar** o **Devamp (salir del bucle)**. |
| **Tiempo de fundido** | acción = Fundido o Iniciar | La duración del fundido (es la Duración de la cue, mostrada aquí). |
| **Parámetro a fundir** | acción = Fundido | Automático, Volumen u Opacidad. |
| **Fundir hasta** | acción = Fundido | Nivel final (fader en dB). |
| **Curva** | acción = Fundido o Iniciar | **Lineal**, **Suave al inicio**, **Suave al final** o **Curva en S**. |
| **Parar el destino al terminar** | acción = Fundido | Para la cue de destino cuando acaba el fundido. |

Una cue de control nueva viene preparada para fundir hasta el silencio y parar.

## Grupo

Contiene cues hijas y las dispara según su **Modo de grupo**:

| Modo | Comportamiento |
|------|----------------|
| **Línea de tiempo** | Todas las hijas empiezan juntas; la pre-espera de cada una es su posición en la línea de tiempo. El grupo termina cuando han terminado todas. Se edita en la pestaña **Línea de tiempo**. |
| **Lista de reproducción** | Las hijas suenan una tras otra. **Repetir** vuelve a empezar hasta que se pare; **Aleatorio** baraja el orden. |
| **Iniciar la primera y entrar** | Dispara la primera hija y deja la siguiente en espera (el cabezal entra en el grupo). |
| **Iniciar la primera y salir** | Dispara la primera hija; el cabezal queda después del grupo. |

![La pestaña Línea de tiempo: cuatro hijas de un grupo como bloques sobre una regla de tiempo](../../images/es/timeline.png)

En la línea de tiempo, arrastra un bloque para cambiar cuándo empieza, o sus bordes para
recortarlo. Los bloques se ajustan unos a otros; mantén pulsada **Alt** para moverlos
libremente. Una cue con un número fijo de vueltas no tiene borde derecho que arrastrar: su
bloque muestra todas las pasadas juntas.

## OBS

Maneja el propio OBS. Un solo campo **Acción** elige lo que hace; los demás solo salen
para las acciones que los necesitan, y los objetos de OBS se eligen en desplegables con
lo que hay en ese momento (**Actualizar OBS** los vuelve a leer).

| Acción | Necesita |
|--------|----------|
| **Cambiar de escena**, **Transición** | **Escena** |
| **Mostrar fuente**, **Ocultar fuente** | **Escena** (vacía = la actual) + **Fuente** |
| **Silenciar**, **Quitar silencio** | **Fuente** |
| **Activar filtro**, **Desactivar filtro** | **Fuente** + **Filtro** |
| **Pulsar atajo** | **Atajo** |
| **Iniciar grabación**, **Parar grabación**, **Iniciar emisión**, **Parar emisión** | — |

Los nombres se buscan al disparar la cue, no al elegirlos. Si después renombras o borras
una escena, una fuente, un filtro o un atajo, no se nota hasta ese momento. Se avisa como
con cualquier otro error de cue: un aviso, y una línea en la pestaña **Registro** que dice
qué no se encontró. Una **Transición** pedida con el Modo Estudio apagado avisa igual.

## OSC

Envía un mensaje OSC a un destino con nombre (se configura en **Ajustes → OSC**).

| Campo | Notas |
|-------|-------|
| **Destino** | Un destino OSC con nombre. |
| **Dirección** | La dirección OSC, por ejemplo `/scene/3/go`. |
| **Argumentos** | Argumentos con tipo: **Entero**, **Decimal**, **Texto**, **Verdadero** o **Falso**. |

## MIDI

Envía mensajes MIDI a un puerto de salida con nombre (se configura en **Ajustes → MIDI**).

| Campo | Notas |
|-------|-------|
| **Destino** | Un destino MIDI con nombre. |
| **Mensajes** | Uno o más mensajes: tipo (**Nota on**, **Nota off**, **CC**, **Cambio de programa**), canal (1–16), número (0–127) y velocidad o valor (0–127; **Cambio de programa** no lo usa). |

## HTTP

Envía una petición HTTP a un destino con nombre (se configura en **Ajustes → HTTP**). La
cue no espera la respuesta; un fallo sale como un aviso de error que se queda en pantalla
hasta que lo descartas, y se anota en la pestaña **Registro**.

| Campo | Notas |
|-------|-------|
| **Destino** | Un destino HTTP con nombre (URL base + cabeceras por defecto). |
| **Método** | `GET`, `POST`, `PUT`, `PATCH` o `DELETE`. |
| **Ruta** | Se añade a la URL base del destino. |
| **Cabeceras** | Cabeceras de esta petición (se combinan con las del destino; mandan las de la cue). |
| **Cuerpo** | El cuerpo de la petición. |

Cómo configurar los destinos OSC, MIDI y HTTP se explica en
[Control externo](09-external-control.md).

## El editor de forma de onda

En las cues de audio y de vídeo, la pestaña **Forma de onda** muestra el audio del clip y
permite editarlo directamente:

![El editor de forma de onda: una región de bucle, fundidos y una envolvente de volumen](../../images/es/waveform.png)

- **Puntos de entrada y salida**: arrastra las marcas de los extremos para recortar dónde
  empieza y dónde acaba.
- **Región de bucle**: con **Bucle** activado, arrastra sus dos marcas. **Devamp** sale del
  bucle y deja sonar el final.
- **Fundidos**: arrastra las marcas de fundido; la curva se elige en el inspector.
- **Posición**: haz clic en la forma de onda para ir a ese punto.
- **Automatización**: activa **Volumen** o **Pan** para editar esa envolvente. Doble clic
  añade un punto, arrastrar lo mueve y doble clic sobre un punto lo quita. Mientras una de
  las dos está activada, hacer clic no cambia la posición.
- **Zoom**: **−** / **+**, o la rueda del ratón. **Mayús** + rueda desplaza.
- **Mono** / **Canales**: una sola forma de onda, o una por canal.

## El editor de deformación (esquinas)

En las cues de vídeo y de imagen, la pestaña **Deformar** permite arrastrar las cuatro
esquinas de la imagen para encajarla en una superficie.

![El editor de deformación: las cuatro esquinas de una imagen fuera de su sitio](../../images/es/warp.png)

**Previsualizar en la salida** muestra la cue en la salida de programa mientras la
ajustas, aunque no esté en marcha: el público también la ve. Con un vídeo añade
reproducir/pausa y una barra de progreso. **Restablecer** devuelve las esquinas a su
sitio.

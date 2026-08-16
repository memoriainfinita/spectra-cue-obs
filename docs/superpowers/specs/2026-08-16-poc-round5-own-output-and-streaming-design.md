# PoC quinta ronda — salida propia y streaming desde disco — diseño

Fecha: 2026-08-16 (sesión 111)

## Objetivo

Responder las dos preguntas que quedan de la quinta ronda del PoC, que hoy son supuestos de C1:

- **Pregunta 2**: si sacar el audio nosotros al dispositivo compra lo que creemos, y cuánto tarda un
  GO en sonar por cada cadena.
- **Pregunta 3**: si el motor puede leer del disco en vez de tener el archivo entero en RAM sin
  perder lo que la cuarta ronda midió.

No implementa nada en el producto. El banco del PoC responde esto mucho más barato.

## Origen

TODO abierto en `state.md`, quinta ronda del PoC, puntos 2 y 3. Lo que los motiva:

| Origen | Qué aporta |
|---|---|
| s104, s105 | Residuo de 1-2 clicks por 30 s que **no** es de Spectra: es el hilo de monitoring de OBS sin CPU en un i5-6500 de 4 hilos. Si hace falta garantía, la salida no debería depender del monitoring |
| s108 | El búfer de audio global de OBS es monótono. Refuerza la salida propia, que entonces quedó fuera de alcance |
| s110, prior art | Ningún actor establecido hace pasar el audio del espectáculo por el compositor. Dentro de OBS ya hay plugins con mezclador propio y salida por ASIO/WASAPI. La compensación de deriva tiene dos implementaciones independientes en el ecosistema, y es **requisito de C2, no de C1** |
| Ronda 5 pregunta 1 (hoy) | Ocho hilos de reloj conviven. `docs/poc-resultados.md` |
| Spec de la cuarta ronda | A4 midió el coste de CPU con el archivo **entero en RAM**, y declara ese hueco: 20 cues de 5 min en float estéreo son ~1,1 GB si se cargan todas |

La latencia de GO a sonido **no se ha medido nunca**, por ninguna de las dos cadenas.

## Decisiones del usuario

| # | Decisión |
|---|----------|
| 1 | La latencia se mide por **loopback en proceso**: un cliente de captura dentro del plugin, sellando con el mismo reloj que sella el GO. Deja fuera el DAC y el altavoz, y así queda declarado |
| 2 | Para la pregunta 2, **manda el dispositivo** (opción 1): un solo productor dirigido por el evento de WASAPI, y el mismo bloque va al dispositivo y a OBS. La opción de dos consumidores sueltos se descarta por esconder la deriva |
| 3 | N cues propias mezclándose en un bus **no** entra en esta ronda |

## Decisiones tomadas al diseñar, no por el usuario

| # | Decisión | Por qué |
|---|---|---|
| 1 | Las tomas de exclusivo y de monitoring van **en serie sobre el mismo endpoint** | El exclusivo se apropia del dispositivo y no puede sonar a la vez que el monitoring. Comparar entre dos endpoints no vale: s109 midió que el nivel grabado depende del endpoint (20000 sale a 31000 por Synaptics y a 4748 por HDMI) |
| 2 | Si el dispositivo no acepta float32 en exclusivo, se convierte a lo que declare `IsFormatSupported` y **la conversión se escribe en el resultado** | Un remuestreo o una cuantización escondidos ahí falsean el recuento de transitorios, que es lo que la toma mide |
| 3 | La nomenclatura de criterios es B para la pregunta 2 y D para la pregunta 3 | A está tomado por los supuestos de la cuarta ronda y C por las vías del producto |

## El obstáculo que da forma a la ronda

**La captura por loopback no puede oír el modo exclusivo.** El loopback de WASAPI toma la mezcla del
motor de audio compartido, y un flujo exclusivo se salta ese motor. La misma sonda que mide el modo
compartido grabaría silencio con el exclusivo, y una toma muda se leería como cero clicks: un
aprobado falso, que es el peor resultado posible.

**Conocido, no verificado.** Es la primera tarea del plan: corrida corta en exclusivo y comprobar
que la grabación sale muda, antes de construir nada encima. La misma trampa que s108 documentó al
revés —una toma muda que se leyó como fallo de la fuente cuando era el canal— y que costó tres
tomas.

## Diseño de la pregunta 2

### Piezas

| Pieza | Dónde | Qué hace |
|---|---|---|
| `WasapiOutput` | `poc/src/wasapi_output.{h,cpp}`, nuevo | Abre un endpoint por id en compartido dirigido por evento o en exclusivo. Negocia formato solo si el pedido no se acepta, y declara lo que negoció |
| Productor dirigido por el dispositivo | `poc_audio_source.cpp`, bajo variable de entorno | Sustituye al hilo de reloj actual: espera el evento, mira `GetCurrentPadding`, rellena desde el mismo `LoopReader`, y entrega **el mismo bloque** al dispositivo y a `obs_source_output_audio` |
| Sonda de latencia | `poc/src/`, nueva | Cliente de captura loopback dentro del plugin; sella con `os_gettime_ns` la primera muestra sobre umbral |
| Disparo `/go` | Servidor HTTP que el PoC ya tiene en 127.0.0.1:42839 | Sella el instante del GO con el mismo reloj y arranca la reproducción desde silencio |

El camino de la cuarta ronda queda intacto y seleccionable: sin la variable de entorno, el hilo de
reloj es el de hoy. Sin eso, la comparación con lo ya medido se pierde.

### La deriva se mide con la traza que ya existe

La marca de tiempo se sigue estampando como ancla más número de bloque, sin cambio. Con el
dispositivo mandando, esa marca y el reloj del sistema se separan al ritmo del cristal del
dispositivo — y la tercera columna de la traza es exactamente esa separación
(`poc_audio_source.cpp`, `os_gettime_ns() - ts`). **No hay que construir instrumento nuevo para el
coste de C2**: `analyze_trace.py` ya lo lee, y su veredicto `growing` pasa de ser un fallo a ser la
medida.

### Por qué hace falta el `/go`

Hoy la fuente arranca sola al cargar la colección de escenas y ya está sonando cuando alguien mira.
Sin un disparo sellado no hay latencia que medir.

### Criterios

| # | Pregunta | Criterio |
|---|---|---|
| B1 | ¿Cuánto deriva el dispositivo contra el reloj de mezcla de OBS? | Corrida de 10 min con el dispositivo mandando: separación marca-reloj en ms/min, más recuento de `adding N milliseconds` y `Restarting source audio`. **Sin umbral de aprobado**: es la cifra que C2 necesita y hoy no existe |
| B2 | ¿Desaparece el residuo de clicks al sacar nosotros? | Transitorios por 30 s en nuestra salida compartida contra el monitoring de OBS, misma señal, mismo endpoint, tomas consecutivas. Se compara contra el residuo conocido de 1-2 por 30 s (s105) |
| B3 | ¿Cuánto tarda un GO en sonar? | Mediana de 10 disparos por cadena |
| B4 | ¿Y en exclusivo? | Primero, si el loopback lo oye. Si sale mudo, la latencia se declara **como modelo** desde `GetStreamLatency` y el reloj del flujo, marcada como no observada, más confirmación de oído del usuario |

El material y el detector son los de la cuarta ronda: `material-48000-plain.wav` (480 Hz, 100
muestras por ciclo a 48 kHz, así que una región en milisegundos enteros es un número entero de
ciclos y una costura correcta es continua por construcción) y el detector de segunda diferencia de
`probe_loop_seam_audible.py`. El material marcado no sirve para contar transitorios: su cambio de
frecuencia en la costura rompe el detector aunque el empalme sea perfecto (medido en s109).

## Diseño de la pregunta 3

Lector incremental detrás del mismo interfaz que hoy ofrecen `DecodedFile` y `LoopReader`: hilo de
lectura de disco, anillo acotado y pre-carga antes del GO. El `LoopReader` de hoy indexa un
`const float*` con todo el archivo detrás; el de streaming tiene que resolver la misma pregunta
—qué muestra toca ahora— sin tenerlo entero.

| # | Pregunta | Criterio |
|---|---|---|
| D1 | ¿Sigue sin haber transitorios en las costuras? | A2 reproducido: transitorios por corrida contra los de la cuarta ronda (1 en 44,69 s, y en t=0) |
| D2 | ¿Siguen entrando las muestras correctas? | A3a reproducido por derivación: desplazamiento 0 y cero muestras distintas frente a la concatenación esperada |
| D3 | ¿Sigue sin derivar la vuelta? | A3b reproducido: intervalos de 2000,0 ms |
| D4 | ¿Está acotada la memoria, y no cuesta más retraso? | Memoria del proceso acotada en una corrida larga, y retraso de traza no peor que el medido hoy |

**Caso forzado, y es el que decide**: una región de bucle cuyo final caiga a mitad del anillo. Es
donde un lector incremental se rompe, y un banco que solo pruebe regiones alineadas no lo vería.

## Las baratas, repartidas en tomas que ya hay que hacer

| Pregunta barata | Dónde entra |
|---|---|
| Corrida de 2-3 horas | Sobre la compilación de streaming: responde duración real y memoria acotada en la misma toma |
| Retrigger y salto mientras suena | Con el endpoint `/go`, que es el mismo mecanismo |
| Pausa y resume del motor propio | Ídem. Con ancla más número de bloque, una pausa deja hueco y hay que reanclar: el mismo error que comete OBS |
| Matriz de formatos (flac, 44.1 cruzando la costura, wav de 24 bits) | Contra el lector de streaming, que es donde el remuestreo por vuelta duele |

## Fuera de alcance

- **N cues propias mezclándose en un bus.** El bus de la ronda 4 no mezcla: `round4_member_audio`
  reemite el miembro que dispare, así que con N miembros ganaría el último. Es código que no existe
  y una pregunta distinta de la que respondió la pregunta 1
- Cualquier cambio en el producto
- La decisión de salir de OBS. Esta ronda produce los números; la decisión se retoma con
  brainstorming, como dice su TODO

## Límites declarados de antemano

- La latencia medida termina en el loopback: no incluye DAC ni altavoz (decisión 1 del usuario)
- El exclusivo puede quedar sin observación directa, solo con modelo y oído (B4)
- Todo se mide en esta máquina, un i5-6500 de 4 hilos, que es donde el residuo de clicks existe
- OBS relanzado limpio en cada toma, y comprobado que no hay líneas `adding N milliseconds` desde el
  arranque: el búfer global es monótono y una toma sobre una sesión que ya bufereó no puede hablar
  de búfer (s108)

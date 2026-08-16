# La frontera del bus con miembros de reloj propio — diseño

Fecha: 2026-08-16 (sesión 115)

## Objetivo

Decidir por dónde pasa la frontera entre código propio y OBS en el camino de audio de una cue, antes
de diseñar C1 sobre el producto.

La tanda no implementa nada en el producto. Mide en el banco.

## Origen

TODO abierto en `state.md`: llevar C1 al producto, con el requisito que s114 le añadió —C1 entrega a
través de una interfaz de sumidero de audio, con `obs_source_output_audio` como primera
implementación y `WasapiOutput` como segunda.

Al empezar el brainstorming de C1 apareció que el requisito admite dos lecturas incompatibles, y que
una de ellas no tiene ninguna medida detrás. El usuario decidió medir antes de diseñar.

## La pregunta

**El mezclador de bus del producto, ¿sigue entregando una mezcla correcta cuando a sus miembros los
gobierna nuestro reloj, y por cuál de las dos fronteras?**

Nadie la ha medido. Lo que hay medido de cada lado:

| Ya medido | Dónde |
|---|---|
| Una fuente del PoC como miembro de un bus (S2), con el bus **reemitiendo**, no mezclando | Ronda 4: A1 mediana 0,132 ms, A2 1 transitorio en 44,69 s y en t=0, A3a exacto |
| Ocho hilos de reloj propio conviviendo en esta máquina de 4 hilos | Ronda 5, pregunta 1 |
| N cues propias mezclándose en un bus | **Nada.** Declarado fuera de alcance en el spec de la ronda 5 |

El bus de la ronda 4 no mezcla: `round4_member_audio` reemite el miembro que dispare. El que mezcla
es el del producto, `on_member_audio` (`host/src/real_obs_backend.cpp:563-641`).

## Las dos fronteras

**F1 — la cue es una fuente de OBS.** Cada cue es una fuente asíncrona privada alimentada por
nuestro hilo de reloj (el productor de la ronda 4, configuración S2). El bus del banco lleva el
mezclador copiado fielmente de `on_member_audio`: el miembro reloj mezcla desde `audio->data`, los
demás desde anillos, y la salida lleva `out.timestamp = audio->timestamp`.

**F2 — la cue entrega directa al bus.** No hay fuente de OBS por cue. El bus tiene la única fuente
de OBS. Dos piezas que F1 no necesita:

- **Reloj de bus propio, y por tirón**: un hilo que despierta por bloque y llama al lector de cada
  miembro pidiéndole **exactamente `frames` muestras**. Ni hilo de reloj por cue, ni anillo entre
  miembro y mezcla.
- **Marca de tiempo propia**: ancla más número de bloque (pieza 3 de la ronda 4), porque ya no hay
  `audio->timestamp` de OBS que copiar.

**Que sea por tirón es lo que decide la frontera, y por poco se queda sin escribir.** Un bus propio
cuyos miembros siguieran teniendo hilo de reloj propio empujando a un anillo heredaría entero el
defecto de F1 descrito abajo, y F2 no compraría nada. Tirando, cada miembro avanza exactamente el
mismo número de muestras por bloque que todos los demás: la alineación entre cues es exacta **por
construcción**, no por que dos relojes coincidan.

Consecuencia que conviene decir: con tirón **no hace falta un hilo por cue**, que era la decisión de
arquitectura que la pregunta 1 de la ronda 5 fue a proteger. Sigue haciendo falta un hilo de lectura
por cue cuando llegue el streaming desde disco, pero ese alimenta un búfer de decodificación por
delante, no marca el paso: si se queda corto, es un agotamiento explícito y registrado, no un
desplazamiento silencioso.

### Recomendación: F2

- Los tres defectos vivos del audio están en la maquinaria asíncrona de OBS, no en nuestra mezcla:
  8 `Restarting source audio` por toma (s114), el búfer global monótono —deuda que su autor lamenta
  (s110)— y la API de posición en milisegundos con `media_time()` reportando el frame decodificado
  por adelantado (s114). F1 hace que cada cue siga cruzando eso; F2 deja cruzando solo el bus.
- El requisito de sumidero de s114 solo significa algo con F2. Con F1 hay dos
  `obs_source_output_audio` por camino de cue, y el día que se reabra salir de OBS el tramo de cue
  hay que rehacerlo igual.
- F2 arregla el defecto del producto en vez de rodearlo: el cursor del lector es la posición real en
  muestras, `media_time()` pasa a ser exacto, y el bucle por sondeo de posición de
  `MediaPlayback::update()` —con `region_armed_`, `dbg_stale_` y el seek que a veces se pierde—
  desaparece, porque la costura ocurre dentro de un bloque.
- El anillo sin drenar (`detach_from_bus`, `real_obs_backend.cpp:460-494`) deja de ser un TODO
  aparcado y pasa a ser código nuestro.

En contra de F2, entero: cero mediciones, un reloj de bus que no existe, y un bus que tendrá que
mezclar dos clases de miembro para siempre, porque las cues de vídeo (`video_cue.cpp:76`) y las de
OBS seguirán entrando por callback de captura.

Y una consecuencia de eso que no conviene dejar implícita: **el tirón da alineación exacta solo entre
miembros nativos.** Un miembro de vídeo sigue empujando a un anillo desde el hilo de audio de OBS, y
respecto a él vuelven a valer los dos comportamientos de la sección de E2. Sincronía exacta entre una
cue de audio y una de vídeo no es algo que F2 compre, y esta tanda no la mide.

**F1 no es un empate, es la red.** Ya está en verde desde S2 y es a donde se cae si F2 no aguanta.
El trabajo de la tanda es refutar F2 si falla.

### Lo que no se finge

Los dos mezcladores son distintos por construcción. F1 tiene que ser fiel a `on_member_audio` porque
ese código es lo que se evalúa, y F2 es de tirón. No es una variable suelta: quién marca el paso del
bus y cómo entregan los miembros **es** la frontera. Queda declarado como tratamiento, no como
confusor controlado.

## Criterios

Letra **E**: A está tomado por la ronda 4, B y D por la ronda 5.

| # | Pregunta | Criterio |
|---|---|---|
| E1 | ¿Deriva el bus con N miembros? | **Asimétrico por construcción, ver abajo.** Corrida de 10 min |
| E2 | ¿Se desalinean los miembros entre sí? | Sobre la derivación del bus: la mezcla contra la **suma de las concatenaciones esperadas**, muestra a muestra. **Asimétrico, ver abajo**: binario en F2 (desplazamiento 0 y cero muestras distintas, igual que A3a), magnitud en F1 |
| E3 | ¿Siguen limpias las costuras con la mezcla encima? | Transitorios en las costuras de cada miembro, cuya posición se conoce. Control: los mismos N miembros con material **más largo que la toma y reproducido una sola vez**, de modo que no haya ninguna costura — ni de región ni de fin de archivo |
| E4 | ¿Qué pasa cuando una cue acaba? | Toma con una cue corta. **F1**: si la corta era el reloj, hueco o salto en la derivación al promocionar; si no, las muestras que su anillo tenía pendientes y no llegaron a la mezcla. **F2**: no hay reloj miembro ni anillo, así que la pregunta es si retirar un miembro a mitad de bloque deja discontinuidad en la mezcla. La atribución a un miembro se hace por su banda de tono, no muestra a muestra |
| E5 | ¿Cuánto cuesta? | Delta de CPU con N=2 y N=4 por cada frontera, contra el reposo de la misma tanda, **en cinco ventanas** (una sola no es legible: s111 midió 26,6% para dos instancias contra 32,3% para una). Cifra, sin aprobado |

E2 es el criterio central: una desalineación entre cues es lo único que un bus mezclador puede
romper y una fuente sola no.

### E1 no mide la misma cantidad en las dos fronteras

En F1 la salida del bus lleva `out.timestamp = audio->timestamp`
(`real_obs_backend.cpp:635`), o sea el reloj de audio de OBS. La tercera columna de la traza —
`os_gettime_ns() - ts` — compararía entonces el reloj de OBS contra el del sistema, que es casi cero
por construcción y **no es deriva nuestra**. En F2 la marca es ancla más número de bloque, y ahí la
columna sí mide lo que se quiere.

Poner las dos cifras en la misma columna sería falso. E1 se parte:

- **F2**: pendiente en ms/min por mínimos cuadrados **sobre medianas por ventana**, no sobre puntos
  crudos (corrección de s113). Contra la mediana de 0,132 ms de A1 en S2 con un miembro.
- **F1**: intervalo de llegada de bloque al bus y su dispersión, más el recuento de
  `adding N milliseconds` y `Restarting source audio` del log. Es lo único que se puede afirmar de un
  bus que hereda la marca de OBS.

### F1 no puede pasar E2 como binario, y por eso E2 pide magnitud

Leído en `on_member_audio`, el mezclador consume de cada miembro no-reloj
`n = min(frames, ring.size())` (`real_obs_backend.cpp:607`). De ahí salen dos comportamientos, y
ninguno es un fallo del banco:

- **Anillo corto** (el productor del miembro va por detrás del reloj): se añaden menos muestras y las
  que faltan se colocan en el bloque siguiente. No se pierde nada; ese miembro queda **desplazado
  hacia atrás para siempre** respecto al miembro reloj.
- **Anillo largo** (va por delante): crece hasta el tope de ~1 s y entonces se tiran las más viejas
  **en silencio** (`:592`), que es un salto hacia adelante en el contenido de ese miembro.

Hoy eso no se ve porque todos los miembros son `ffmpeg_source` y cabalgan el mismo reloj de audio de
OBS. Con un hilo de reloj por cue dejan de cabalgarlo, y basta un desajuste mínimo para que uno de
los dos casos ocurra alguna vez en una corrida.

Así que **E2 en F1 no es aprobado o suspenso: es una cifra.** Desplazamiento de cada miembro respecto
al reloj en función del tiempo, en muestras por minuto. El binario "desplazamiento 0 y cero muestras
distintas" se le sigue exigiendo a F2, donde el tirón lo hace alcanzable por construcción.

**E4 observa, no arregla** (decisión del usuario). El arreglo del anillo es parte del diseño de C1.

En F2 solo aplica la segunda rama de E4: con reloj de bus propio ningún miembro es el reloj, así que
no hay promoción que medir. Que la rama desaparezca es parte de lo que se compara.

En F1 el reloj es **el primer miembro atado**, por elección del propio código
(`real_obs_backend.cpp:446-448`). Como eso decide qué rama de E4 se ejerce, la toma de E4 en F1 se
hace **dos veces**: con la cue corta siendo el miembro 0, que es el reloj, y siendo el miembro 1, que
no lo es.

## N

**N = 2 y N = 4.** Dos es donde empieza a haber mezcla; cuatro es una escena realista. La pregunta 1
de la ronda 5 ya midió que ocho hilos de reloj conviven, así que lo nuevo aquí es la mezcla, no la
concurrencia.

## Material

- **Un tono de cuerpo distinto por miembro**, de ciclo entero a 48 kHz y no armónicos entre sí. Las
  frecuencias exactas las fija el plan y las verifica un test de fuga antes de medir nada: s114
  midió que un tono puro de 400 Hz fuga más al bin de 600 que al de 480.
- **Amplitud escalada para que la suma de N no sature.** El grifo cuantiza a int16
  (`host/include/spectra_host/derivation_tap.h:52-67`); cuatro miembros a amplitud plena recortan, y
  el recorte se leería como error de mezcla.
- **La mezcla esperada se calcula**: `expected_loop` por miembro, sumadas. Es lo que mantiene vivo
  A3a al sumar.
- **Se suma en float y se cuantiza después**, nunca al revés. Sumar cuantizaciones da un redondeo
  distinto del que produce el grifo y E2 fallaría sin que nada esté mal. Misma clase de error que el
  32767 contra 32768 que en s108 desvió el 98% de las muestras un LSB y dejó un bucle exacto con
  aspecto de inexacto.
- **Sin remuestreo**: material a 48000, que es la tasa de mezcla verificada en los cuatro logs de
  s114. Es lo que hace posible una comparación exacta muestra a muestra, y se verifica en el log de
  cada toma, no se supone.

### Fase relativa: sin esto E2 no se puede calcular

La suma esperada necesita el desfase de cada miembro **conocido a priori**. Medirlo de la propia
grabación sería circular: se estaría midiendo justo lo que E2 pregunta.

- **Los N miembros arrancan del mismo disparo dentro del banco, en el mismo bloque, con desfase
  cero.** Cualquier escalonado, si más adelante hace falta, es un desplazamiento entero en muestras
  fijado por configuración, no observado.
- **Las regiones de bucle son distintas por miembro**, de longitudes que no sean múltiplos entre sí.
  Con la misma región en todos, las costuras coinciden y la mezcla no se pone a prueba: es el caso
  fácil, y no es el de un espectáculo. Regiones distintas reparten las costuras y además hacen a E3
  atribuible, porque la posición de cada costura identifica a su miembro.

### Canales: la tanda corre en mono, y eso deja algo sin probar

El bus del producto mezcla en estéreo (`mix_channels_{2}`, `real_obs_backend.h:130`); el bus del PoC
emite `SPEAKERS_MONO` (`poc/src/plugin-main.cpp:830`) y su decodificador toma solo el primer canal
(`poc/src/decode_to_ram.h:9`). El grifo escribe un solo canal y los analizadores leen un array plano.

La tanda corre **en mono**. Ensanchar grifo y analizadores a estéreo a mitad de una tanda es
exactamente el cambio de instrumento que rompe la comparabilidad con las rondas 4 y 5.

Consecuencia, dicha entera: con material mono el canal 1 del bus queda en ceros, así que la tanda
**no prueba** el camino por canal del mezclador ni el panorama por miembro (`chan_gain`,
`real_obs_backend.cpp:574-576`). Estéreo pasa a ser requisito explícito del diseño de C1, donde el
decodificador tiene que producir N canales de todos modos.

## E3 se mide sobre la derivación

A2 grabó porque preguntaba si se oía. Aquí la pregunta es si la costura es continua en lo que
entregamos, y eso se ve antes de OBS.

Consecuencia: fuera el endpoint, el monitoring, el AAC, el suelo de ruido y la exigencia de máquina
en silencio. **Cero grabaciones en toda la tanda.**

Límite declarado: no dice nada sobre audibilidad, que A2 ya respondió para un miembro.

## Tomas

Alternadas F1/F2 **dentro de cada pareja comparable**, no en bloques por frontera, mismo día, misma
versión de OBS, `run_take.ps1` relanzando limpio.

**E5 corre en tomas propias sin derivación.** Compartirlas con E2 y E3 mediría además la escritura a
disco, que es el motivo por el que A4 la apagó y por el que la corrida de 10 min la lleva quitada.

| Toma | Para | Derivación |
|---|---|---|
| Reposo, cinco ventanas | Suelo de E5 | — |
| F1 y F2, N=2 y N=4, ~60 s | E2, E3 | puesta |
| F1 y F2, N=2 y N=4, ~60 s | E5 | **quitada** |
| F1 y F2, N=4, 10 min | E1 | **quitada**: escribe a disco y contaminaría la medida del reloj, igual que en A4 |
| F1 con una cue corta, N=4, dos veces: la corta como miembro 0 y como miembro 1 | E4, las dos ramas | puesta |
| F2 con una cue corta, N=4 | E4, segunda rama (en F2 no hay miembro reloj) | puesta |
| Control sin región de bucle, N=4, por frontera | Suelo de E3 | puesta |

## Qué invalida una toma

- **Cualquier miembro con cero muestras entregadas.** La traza lleva un contador por miembro y se
  comprueba antes de analizar nada. s108 y s109 perdieron tres tomas por silencio, y una toma muda se
  lee igual que un resultado. No basta con que la mezcla tenga señal: cuatro miembros de los que
  suenan tres dan una mezcla con aspecto perfectamente sano.
- Líneas `adding N milliseconds` **antes** de arrancar la reproducción: el búfer global es monótono y
  una toma sobre una sesión que ya bufereó no puede hablar de búfer (s108).
- Un log que no declare la mezcla a 48000. Sin eso hay remuestreo en medio y E2 no es exacto.
- Compilar o correr tests durante la toma. Costó repetir una toma en s113.

## Ubicación

El banco de C++ **no se mueve de `poc/`** durante esta tanda, por la regla que su propio TODO fija:
moverlo a mitad de una tanda de medición rompe la comparabilidad.

Los analizadores de Python ya están en `tools/audio_bench/` desde s114.

## Fuera de alcance

- Cualquier cambio en el producto.
- Arreglar el anillo sin drenar (E4 observa).
- El diseño de C1, que es lo que esta tanda desbloquea.
- Streaming desde disco y la vía D, que entran en el brainstorming de C1.

## Límites declarados

- Un juego de material, una tasa, una máquina, una versión de OBS.
- Mono: el camino por canal del mezclador y el panorama por miembro quedan sin probar (ver Canales).
- El mezclador de F1 en el banco es una copia de `on_member_audio`, no el producto. Una divergencia
  al copiar se leería como resultado de la frontera: se verifica línea a línea contra el original y
  se anota.
- Si las browser sources de jamming del usuario están cargadas, entran por igual en las dos
  fronteras (s114).

## Qué se decide con cada resultado

| Resultado | Decisión |
|---|---|
| F2 pasa E1-E4 | C1 se diseña sobre F2, con el sumidero en la salida del bus como único punto de contacto con OBS |
| F2 falla E2 | El tirón no da la alineación exacta que se le supone por construcción, y entonces hay un defecto en el mezclador propio, no en la idea. Se investiga en el banco antes de caer a F1 |
| F2 falla E1 | La marca ancla más número de bloque no gobierna un bus con N miembros. Se cae a F1, que hereda la marca de OBS y ya está en verde desde S2; el sumidero queda como interfaz sin la segunda implementación barata |
| E2 en F1 da un desplazamiento grande | Es el resultado esperado y **el argumento cuantificado para F2**: mide lo que cuesta que cada cue lleve su propio reloj contra un mezclador que no lo espera |
| Los dos fallan E2 | El problema no es la frontera sino el mezclador. Se investiga en el banco antes de tocar el producto |
| F2 pasa con E5 muy peor que F1 | No mata F2: se anota el coste y se decide si esta máquina es el objetivo o el peor caso, como en A4 |
| E4 sale mal en F1 | Confirma con número el TODO aparcado del anillo, y es un argumento más para F2, donde ese código es nuestro |

## Huecos corregidos

Dos batidas. La primera, tres pasadas: dos por escenarios y una tercera contra el código. La segunda
volvió a leer `on_member_audio` línea a línea y encontró uno que cambiaba el diseño, no la redacción.

### Segunda batida

| # | Hueco | Corrección |
|---|---|---|
| H1 | **El que cambiaba el diseño.** F2 estaba escrito como reloj de bus que tira de anillos, con los miembros conservando su hilo de reloj. Así F2 hereda entero el defecto de F1 y no compra nada | F2 es **por tirón**: el reloj del bus pide `frames` exactas al lector de cada miembro. Sin hilo por cue y sin anillo entre miembro y mezcla. La alineación pasa a ser exacta por construcción |
| H2 | **E2 no podía pasar en F1 y se pedía como binario.** El mezclador consume `min(frames, ring.size())` (`:607`): un anillo corto desplaza al miembro para siempre y uno largo salta al llegar al tope (`:592`). Con un reloj por cue, uno de los dos ocurre | E2 asimétrico: binario en F2, magnitud en F1 (desplazamiento por minuto y por miembro) |
| H3 | **E5 compartía toma con la derivación puesta**, que es lo que el propio spec prohíbe para medir CPU desde A4 | E5 en tomas propias sin derivación, y en cinco ventanas (s111) |
| H4 | El control de E3 decía "sin región de bucle", pero un material más corto que la toma acaba y produce costura de fin de archivo | Control con material más largo que la toma, reproducido una vez, sin ninguna costura |
| H5 | E4 en F2 estaba redactado sobre anillos que con el tirón no existen | Reescrito: en F2 la pregunta es si retirar un miembro a mitad de bloque deja discontinuidad |
| H6 | La tabla de decisiones seguía leyendo E1 y E2 como comparables entre fronteras después de partirlos | Filas reescritas, y añadida la que dice qué significa un desplazamiento grande en F1 |

### Primera batida

| # | Hueco | Corrección |
|---|---|---|
| G1 | Las regiones de bucle de los miembros sin definir. Con la misma región en todos, las costuras coinciden: el caso fácil, y E3 no puede atribuir un transitorio a su miembro | Regiones distintas por miembro, de longitudes no múltiplas entre sí |
| G2 | **E2 no era calculable**: la suma esperada necesita el desfase de cada miembro, y medirlo de la propia toma es circular | Arranque único con desfase cero, y cualquier escalonado como desplazamiento entero fijado por configuración |
| G3 | Sin fijar qué miembro es el reloj en F1, la toma de E4 ejercía una rama u otra por azar del orden de atado | El reloj es el primer miembro atado (`real_obs_backend.cpp:446-448`); la toma se hace dos veces |
| G4 | Ninguna comprobación positiva de que los N miembros suenan. Cuatro miembros de los que suenan tres dan una mezcla de aspecto sano | Contador de muestras por miembro en la traza, comprobado antes de analizar |
| G5 | **Resultado falso**: sumar cuantizaciones en vez de cuantizar la suma da un redondeo distinto del grifo y E2 fallaría sin que nada esté mal | Sumar en float y cuantizar después |
| G6 | El remuestreo no estaba descartado, y con él la comparación exacta de E2 no existe | Material a 48000, verificado en el log de cada toma |
| G7 | El tope de anillo de ~1 s de `on_member_audio` tira las muestras más viejas en silencio (`:592`); con relojes independientes eso pasará, y se habría leído como defecto del banco | Declarado como resultado de F1. La segunda batida lo amplió: ver H2 |
| G8 | **E1 no medía la misma cantidad**: en F1 la marca es la de OBS (`:635`), así que la columna de la traza compara el reloj de OBS contra el del sistema, no deriva nuestra | E1 partido, con instrumento declarado por frontera |
| G9 | El número de canales sin decidir, con el bus del producto en estéreo (`real_obs_backend.h:130`) y el del PoC en mono (`plugin-main.cpp:830`) | Mono, con la consecuencia escrita: el camino por canal y el panorama por miembro quedan sin probar, y estéreo pasa a requisito de C1 |

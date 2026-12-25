# Suite de pruebas de audio — diseño

Fecha: 2026-08-20 (sesión 122). Estado: aprobado sección a sección en conversación, sin implementar.

## Qué es

Una suite interna de desarrollo que mide el audio del producto dentro de OBS, da números con
margen, y sirve de red de regresión al modificar el motor o añadir tipos de cue.

No es la herramienta del usuario. Esa —el informe de capacidad de máquina, que un operador corre
para saber si su PC aguanta su show— queda **aplazada hasta terminar la app** (decisión del usuario
en esta sesión). Lo que se decidió sobre ella y sigue vivo: se pronunciaría contra un baremo fijo
**y** contra el show del usuario, y correría sobre la sesión viva de OBS.

## Nivel único: real, dentro de OBS

Se descartó el esquema de dos niveles (uno rápido sin OBS, otro real). La suite mide siempre con
OBS corriendo. El objetivo de tiempo se persigue cambiando la forma de la tanda, no bajando el
valor probatorio.

Consecuencia aceptada: **la red de cada commit siguen siendo los tests unitarios** (261 casos en
core, 626 en host, según `state.md` s121). Una tanda de minutos no se corre en cada cambio, así que
un fallo del motor lo tiene que seguir cazando un test, no la suite.

Suelo duro: el tiempo real. Dentro de OBS no se puede medir 30 s de audio en menos de 30 s. Un
criterio que pide longitud paga longitud.

## Arquitectura de una tanda

Un proceso de OBS, varias pasadas dentro, un informe. Cuatro piezas:

- **El corredor** (`run_suite.py`): arranca OBS con `SPECTRA_DERIVE`, espera al marcador del puente
  en el log —no a un sleep fijo, como ya hace `take_loop_region.py:121-131`—, recorre los
  escenarios y cierra con las esperas escaladas que s121 arregló. Único que sabe de procesos.
- **El escenario**: monta sus cues sobre el puente, dispara, espera su audio, para. No arranca ni
  cierra OBS. Habla con el panel por CDP a través de `Obs` y `Panel`, que hoy viven en
  `tools/debug/probe_cue_clicks.py` y de donde ya tira `take_loop_region.py`. Es una dependencia
  fuera de `tools/audio_bench/`, y conviene que esté dicha: el banco no es autónomo.
- **Los analizadores**: los 15 módulos que ya viven en `tools/audio_bench/` (13 con test). Los que
  leen la señal no se tocan; los que leen el log admiten una ventana temporal (ver más abajo).
  Cambia sobre todo quién los llama.
- **El informe**: uno por tanda.

### Comprobaciones previas del corredor

Antes de arrancar OBS, y abortando la tanda si fallan:

- **El dll desplegado es más nuevo que el último C++ tocado.** Un binario viejo miente con la misma
  confianza que uno nuevo, y en s121 costó tres vueltas de medición. La comprobación es de fechas,
  y su resultado va en la cabecera del informe.
- **El show que abre la sesión** es el de la suite, no el del usuario, y la tanda no escribe sobre
  él: el autosave se aparta como ya hace `take_loop_region.py` (`aside_autosave`). Ese apartado deja
  archivos junto al show; el corredor los borra al terminar en verde y los deja al fallar.

### De dónde sale la reducción de tiempo

Coste de hoy, leído de `take_loop_region.py`: arranque de OBS y carga de la colección de escenas
por toma, 4 s de asentamiento (`:303`, `:305`), `span + 3` de reproducción en tiempo real (`:341`)
y cierre (`:159`).

Tres palancas:

1. **Un solo arranque para toda la tanda.** La regla "una toma sale de un proceso fresco" existe
   por **un** criterio: el búfer global de OBS es monótono (s108), así que una sesión que ya
   reprodujo no puede hablar de bufferizado. Los demás criterios no dependen de la historia de la
   sesión.
2. **Varios criterios por pasada.** Hoy cada toma mide una cosa. Una pasada con varias cues sobre
   varios buses da a la vez alineación de arranque, deriva entre miembros, costura y secos.
3. **Material más corto donde el criterio es local.** Con reserva: menos vueltas es menos capacidad
   de ver una deriva lenta. Se decide por criterio y se deja escrito por criterio, no con un número
   global.

Estimación: de un cuarto de hora a dos o tres minutos. [PENDIENTE: sin medir; el número sale de la
primera tanda real]

### Cuatro decisiones de la arquitectura

- **El escenario del búfer se lleva su propio arranque.** C5 muere en cuanto la sesión reproduce.
  Es el primero de la tanda y sale en su propio proceso. Única excepción a la sesión compartida.

- **La derivación se parte por longitud leída, no por marca ni contando segundos.** El corredor lee
  cuántas muestras tiene la derivación **justo antes** de que el escenario dispare, y ese número es
  el origen base de su trozo; los analizadores corren sobre un recorte desde ahí, y dentro de él la
  marca refina como hoy. Es un hecho leído del archivo, no una estimación.

  Por qué no por marca, que era la idea inicial: `head_origin` devuelve `runs[0]`, la **primera**
  marca de cabecera del archivo (`derivation_origin.py:82`), y `locate` acota la búsqueda a los
  primeros 90 s (`SEARCH_MS`). En una derivación continua, del segundo escenario en adelante todos
  se localizarían sobre la marca del primero, y pasados los 90 s no se localizaría ninguno.

  Funciona porque el tap parchea la cabecera y hace `fflush` en cada escritura
  (`derivation_tap.h`): la longitud del archivo es verdad viva, no algo que solo cuadre al cerrar.

- **No hay una derivación: hay una por bus.** `derivation_file_name(base, bus_name)` escribe
  `<base>-<bus>.wav`. Un escenario de dos buses lee dos archivos, así que en `criteria` **cada
  criterio nombra su bus**. Un criterio sin bus en un escenario multibús es un error del escenario,
  no un valor por defecto.

- **Los criterios que salen del log se acotan por ventana temporal.** Reinicios (C4), bufferizado
  (C5), secos, holgura de prefetch y pico de bus se cuentan hoy sobre todo el texto del log
  (`take_guards.py:26`), lo que en una sesión compartida no es atribuible a ningún escenario. Las
  líneas de OBS llevan `HH:MM:SS.mmm` (comprobado en el log del 2026-08-20 07:00:24), así que el
  corredor apunta el reloj de pared de entrada y salida de cada escenario y los lectores filtran por
  esa ventana. **Los lectores de log admiten ventana**: es el único cambio que esta suite mete en
  los analizadores existentes.

## La unidad de escenario

Un módulo Python con forma declarada, no un archivo de datos. Un formato puro de datos funciona
hasta el primer escenario que necesita algo no previsto, y entonces hay un mini-lenguaje a medias
**y** código.

Seis campos:

| Campo | Qué es |
|-------|--------|
| `name` | Cómo sale en el informe |
| `material()` | Qué archivos necesita, generados por `make_material` |
| `build(panel)` | Monta las cues sobre el puente; devuelve qué disparó |
| `duration()` | Segundos de audio que tienen que sonar |
| `criteria` | Qué se lee de su trozo, y **de qué bus** cada cosa |
| `bounds` | Umbral de cada criterio, con su origen |

Añadir una prueba —por un cambio del motor o por un tipo de cue nuevo que traiga un plugin— es
escribir esas seis cosas. El corredor no cambia, y los analizadores tampoco **mientras el criterio
ya exista**; uno nuevo es un módulo nuevo (ver Alcance).

Sobre las marcas: `make_material` las tiene fijas —`MARK_MS = 100`, cabecera y cola con tonos
dados— y no admite una marca por escenario, y `make_plain` y `make_member` no llevan ninguna. No
hace falta: el troceo por longitud ya aísla, y dentro del trozo `head_origin` encuentra la primera
marca, que es la del propio escenario.

### Ciclo de vida de un escenario

- **Los buses son de la sesión, no del escenario.** Los crea el corredor una vez al abrir la sesión,
  todos los que cualquier escenario vaya a necesitar, y nadie los destruye hasta cerrar. Razón dura:
  el tap se crea **con el bus** (`real_obs_backend.cpp:386`) y `derivation_file_name` lo nombra por
  el **nombre del bus**, que se abre con `"wb"`. Un escenario que destruyera su bus y otro que
  recreara uno con el mismo nombre **truncarían el archivo**, y con él el trozo de todos los
  escenarios anteriores. El escenario del búfer, que corre en su propio proceso, crea el mismo
  juego de buses para que lo que mida sea representativo.
- **Desmontaje después de cada uno: las cues, solo las cues.** El escenario borra las que creó antes
  de devolver el control. Sin eso el show acumula, y el escenario 7 —la pasada de carga— mediría una
  carga que nadie pidió.
- **Espera**: el corredor duerme `duration()` más un margen fijo y luego para el transporte, como
  hace hoy `take_loop_region.py:341` con `span + 3`. El margen es del corredor, no de cada
  escenario, para que no se ajuste a ojo escenario a escenario.
- **Fallo a mitad de tanda**: si un escenario revienta, sale **no medido** y **la tanda sigue** con
  el siguiente, salvo que lo que falle sea el proceso de OBS o el puente, que abortan. Un escenario
  roto no puede costar los seis que quedan.

### Registro y selección

- Los escenarios se registran en una **lista explícita y ordenada**, no por descubrimiento del
  directorio. El orden importa —el del búfer va primero y en su propio proceso— y un orden que
  depende de cómo liste el sistema de archivos es un orden que cambia solo.
- `run_suite.py --only <nombre>` corre uno. Es el uso diario mientras se trabaja en algo, y sin
  eso la suite solo sirve al terminar.

### Umbrales

- El informe da **margen, no veredicto a secas**: número medido, umbral, cuánto sobra. Un criterio
  que pasa por los pelos y uno que pasa con diez veces de holgura son la misma palabra y no la
  misma salud, y es la holgura la que transfiere a otra máquina.
- Cada umbral lleva **de dónde sale**: qué sesión lo midió y sobre qué máquina. Los que ya existen
  vienen de las tandas novena y décima (`docs/archive/poc-resultados.md`).
- Un umbral que no existe nace `[PENDIENTE]` y su criterio sale **no medido**, nunca pasado. Es la
  regla que `read_criteria.py` ya se aplica.

## El informe

Dos salidas de la misma tanda:

- **Texto**: una fila por criterio con medido, umbral, margen y origen del umbral. Cabecera con
  versión de OBS, fecha del dll, máquina y duración total — sin eso, dos informes de días distintos
  son dos cosas distintas creyéndose la misma.
- **JSON**, y un modo `--compare a.json b.json` que enseña la deriva criterio a criterio. Es lo que
  convierte la suite en red de regresión: no "sigue pasando", sino "el margen de C2 se ha comido la
  mitad desde la tanda anterior". Cuando el juego de escenarios cambió entre las dos tandas, los
  criterios que solo están en una salen como **aparecido** o **desaparecido**, nunca comparados
  contra nada; y si la cabecera difiere en versión de OBS, dll o máquina, la comparación lo dice
  arriba antes de enseñar un solo número.

### Dónde quedan los archivos

Derivaciones, recortes y logs copiados van a un directorio por tanda bajo `%TEMP%`, con la fecha en
el nombre, como ya hacen las tomas de hoy. **No entran en el repo**: una derivación de una sesión
larga son decenas de MB (una toma cuyo OBS se quedó abierto dejó 17 MB, según
`derivation_origin.py`), y son de la máquina que las tomó.

El corredor **no borra nada al fallar** —esos archivos son la única forma de entender qué pasó— y
al terminar en verde borra las derivaciones y los recortes, dejando el informe. Las tandas viejas se
acumulan hasta que alguien las tire, que es preferible a que la suite borre la prueba de un fallo
que aún no se ha mirado.

Tres reglas:

- Un escenario que no pudo correr sale **no medido**, nunca pasado. Falta un archivo, OBS no
  levantó, la derivación no creció: todo eso es ausencia de medida.
- **Código de salida distinto para fallo y para no medido**, y cuando hay de los dos manda el
  fallo: un rojo escondido detrás de "faltan medidas" es un rojo que nadie mira. Desde un script se
  confunden si comparten código.
- **No se commitea una tanda como referencia.** Los umbrales viven en el repo con su origen; los
  números medidos son de la máquina que los tomó. Congelar una tanda convierte una máquina concreta
  en el criterio del proyecto.

## Alcance

Dentro: todo lo que se lee de la derivación — audio, envolventes, transporte, encaminamiento y
sincronismo con vídeo.

Fuera por ahora: las cues que no hacen ruido (MIDI, OSC, HTTP, control). "¿Disparó a tiempo?" es
una pregunta legítima, pero se contesta con marcas de tiempo del registro de eventos, que es un
segundo instrumento. Barato de añadir después; mezclarlo ahora deja dos bancos a medio hacer.

### Criterios existentes

De `tools/audio_bench/read_criteria.py`, leídos ya de una toma:

| Criterio | Qué mide |
|----------|----------|
| C1 | Marcas intactas por vuelta |
| C2 | Periodo del bucle |
| C3 | Transitorios en la costura |
| C4 | Reinicios de fuente |
| C5 | Bufferizado |
| C6 | Exactitud muestra a muestra contra el archivo |
| C7 | N cues mezcladas exactas |

Además: secos, holgura de prefetch, pico de bus con muestras fuera de escala.

### Criterios que hay que inventar

Los siete de arriba cubren los escenarios 1, 2, 3 y 7. Los escenarios 4, 5 y 6 **no tienen criterio
hoy**, y eso acota la promesa de que los analizadores no se tocan: hacen falta lecturas nuevas, con
su módulo y su test.

| Escenario | Lectura que falta |
|-----------|-------------------|
| 4, envolventes | La ganancia aplicada sigue la curva pedida: envolvente medida contra la programada, con tolerancia |
| 4, transporte | `pause`/`resume`/`seek` dejan la posición del archivo donde toca, leída de la señal |
| 5, encaminamiento | Lo que llega a cada bus es lo que sus sends dicen, y el balance y el volumen de bus están aplicados |
| 6, vídeo | Desfase entre el audio de una cue de vídeo y el de una de audio disparadas juntas, y **que el pan de la de vídeo suene** |

Umbrales de las cuatro: `[PENDIENTE]` hasta la primera tanda que las mida.

### C6 y C7 no valen en todos los escenarios

`unity_gain_problems` (`take_guards.py`) invalida hoy **la toma entera** si la ganancia de una cue
no es 1.0, porque la comparación exacta se hace contra el archivo y cualquier ganancia mueve todas
las muestras. Los escenarios 4 y 5 tienen ganancia distinta de la unidad **por definición**: son
fades, sends y volumen de bus.

Así que la guarda pasa de ser **por toma** a ser **por criterio**: bloquea C6 y C7 en el escenario
donde la ganancia no es unitaria, y no toca a los demás. Un escenario que declare C6 con ganancia no
unitaria es un error del escenario.

### Primera hornada de escenarios

1. **Búfer** — arranque propio, no dispara nada; C5 y lo que crece al construir los buses (los
   ~150 ms del TODO, medidos en s121).
2. **Bucle simple** — C1, C2, C3, C6, secos, holgura.
3. **Mezcla de N cues** — C7, deriva entre miembros, alineación de arranque.
4. **Envolventes y transporte** — fades de volumen y pan, `pause`/`resume`/`seek`. Sin C6 ni C7.
5. **Encaminamiento** — sends, dos buses, balance y volumen de bus. Sin C6 ni C7.
6. **Sincronismo con vídeo** — cubre el hueco del pan (ver Dependencias).
7. **Pasada de carga** — todo a la vez; el escenario que se parece a un show. Mide **secos,
   holgura de prefetch, reinicios y pico de bus**, no exactitud: bajo carga, lo que se pregunta es
   si el motor aguanta, no si la muestra cuadra.

## Por qué no es un plugin

Pregunta del usuario en esta sesión. La suite no se hace como plugin del panel:

- **El instrumento no debe ser parte de lo que mide.** Un plugin corre dentro del sistema de
  plugins, del panel y de la sesión que juzga. Un fallo del sistema de plugins rompería justo lo
  que tenía que cazarlo.
- **No puede arrancar un OBS limpio.** C5 exige proceso fresco y un plugin vive dentro del proceso.
- **Habría que reescribir los analizadores en JS.** Son 15 módulos de Python, 13 con test, y en
  s121 uno de ellos (`locate_mix`) resultó estar mintiendo con `mismatch 0`. Dos implementaciones
  del mismo análisis garantizan que algún día discrepan sin saber cuál miente.
- **Lee el log de OBS** (reinicios, bufferizado, secos, holgura). Desde el panel eso es leer
  archivos a través de una capacidad.

**Decisión diferida**: la cara del usuario sí es un plugin natural —mide sobre la sesión viva, que
ya se aceptó como medida más débil, necesita interfaz y es opcional por usuario. Si acaba siéndolo,
o se reescriben los análisis en JS (dos instrumentos otra vez) o **el host expone las lecturas en
C++** y las llaman los dos, el banco de Python y el plugin. La segunda es la buena; hoy es
prematura. Quien la retome no debería descubrir este dilema desde cero.

## Dependencias

### Dura: la tarea 20 de C1 va antes

Con las dos cadenas vivas, cada escenario nace con un `if` de dos caminos y los umbrales se medirían
sobre una cadena a punto de desaparecer.

**El camino viejo no hace falta como motor, pero borrarlo no es solo borrar.** Comprobado leyendo el
código en esta sesión:

- El grifo se lee una vez por sesión de OBS (`host/src/c1_tap.cpp:18`).
- `on_member_audio` **no desaparece** con la tarea 20: con C1 abierto sigue siendo la puerta por la
  que entra el audio ajeno, es decir las cues de vídeo, decodificadas por una media source de OBS
  (`real_obs_backend.cpp:622-643`). Lo que se retira es su mitad mezcladora.
- **Hueco real: el pan por fuente.** El camino viejo lee `obs_source_get_balance_value(source)` y
  atenúa el canal contrario (`real_obs_backend.cpp:649`). El camino de C1 aplica solo ganancia antes
  de `push_foreign`, y `AudioClock::push_foreign` (`audio_clock.h:52`) no recibe pan. Las cues de
  vídeo sí tienen envolvente de pan (`video_cue.cpp:43` → `set_source_balance`,
  `real_obs_backend.cpp:563`). Hoy, con `SPECTRA_C1=1`, **el pan de una cue de vídeo no suena**.
  Portarlo va antes de cortar; si no, el escenario 6 nace midiendo un agujero conocido.
- El balance **de bus** sí está portado: lo aplica `ObsSourceSink` (`obs_source_sink.cpp:21-29`).

`SPECTRA_DERIVE` deja de ser grifo temporal del banco: pasa a ser la instrumentación de la que vive
la suite y se queda.

### No es dependencia

Sacar de `poc/` lo que queda de C++. Esas suites son del PoC y de la salida propia, que está
aparcada; esta suite no las consume. Se hace después, y no a mitad de una tanda.

## Piezas nuevas

Todas en `tools/audio_bench/`:

| Pieza | Qué hace |
|-------|----------|
| `obs_session.py` | Arrancar, esperar al puente, cerrar. Sale de `take_loop_region.py`, que hoy lo tiene dentro |
| `run_suite.py` | El corredor |
| `scenarios/` | Un módulo por escenario |
| `bounds.py` | Umbrales con origen |
| `report.py` | Texto, JSON y `--compare` |
| Módulos de las lecturas nuevas | Uno por criterio de los escenarios 4, 5 y 6, cada uno con su test |

`take_loop_region.py` sigue funcionando sobre `obs_session` hasta que la suite lo absorba, y
entonces se retira.

## Pruebas del propio banco

Cada módulo nuevo con su test, como los 13 que ya hay en `tools/audio_bench/`.

Condición que viene de s121: **el test del instrumento se hace contra una respuesta conocida**, una
toma sintética construida con desplazamientos que sabemos, no contra su propia salida. `locate_mix`
pasaba sus tests y contestaba al revés.

## Nota de contexto ya existente

El motor ya se conduce offline en los tests: `AudioClock` con `FakeAudioSource` y `FakeBusSink`
(`host/tests/fake_bus_sink.h`), y `test_audio_clock_rt.cpp` reemplaza `operator new` global para
contar asignaciones en el render. Lo que falta no es conducción: un test afirma un booleano, no
produce un número.

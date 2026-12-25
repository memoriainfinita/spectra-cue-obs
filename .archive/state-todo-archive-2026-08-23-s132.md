---
archived: 2026-08-23 (sesión 132)
source: state.md, sección TODO > Cerrado, párrafos hasta s128
---

# TODO > Cerrado archivado en el mantenimiento de la sesión 132

Texto literal, movido por concatenación y sin editar una línea. Se archivan los párrafos de cierre
hasta s128; en `state.md` quedan los de s129, s130 y s131.

Plan de trabajo de la sesión 62, las 24 entradas terminadas y la lista de hitos:
`.archive/state-todo-closed-2026-08.md`. El detalle de cada una está en History.

Triaje de s112: clicks de monitoring, búfer global monótono y búsqueda por escritura del
Dropdown, cerrados; texto literal en `.archive/state-todo-archive-2026-08-16-s112.md`.

Quinta ronda del PoC, cerrada en s113: preguntas 1 y 2 medidas, resultados en
`docs/archive/poc-resultados.md`. La 3 sigue viva dentro del TODO de C1-al-producto.

Sexta tanda, s114: producto contra C1 con el mismo instrumento y el mismo día. Cierra la duda de si
los números de s107 eran comparables con los del PoC. No lo eran, y el diagnóstico cambió.

Undécima tanda, s123: la suite de audio ejecutada entera. Cierra el plan de la suite, la tarea 20 de
C1 (el camino viejo fuera), el pan de vídeo, y el bucle del producto, que era lo que C1 venía a
arreglar: periodo 2000,0 ms, exactitud contra la concatenación y cero reinicios, medidos por la
suite y no por una toma suelta. Cierra también la decisión sobre los dos grifos: `SPECTRA_DERIVE` se
queda como instrumentación de la suite y `SPECTRA_LOOP_DEBUG` como instrumento del bucle de vídeo.

Séptima tanda, s117: la frontera del bus medida bajo las dos lecturas. F2 gana en todos los
criterios que discriminan y C1 se diseña sobre ella. Cierra también el TODO del anillo de s107,
con número.

El lector que se secaba tras un seek, s126: era una carrera entre el hilo del motor y el del
prefetch sobre el mismo lector, no la lógica del anillo. Detalle en History.

Lote de TODOs baratos, s125: el arranque tras matar OBS, la escritura serie que congelaba el bridge,
la colisión de nombres de bus por mayúsculas, el traslado de `poc/` y E5. Cinco frentes fuera de la
lista en una sesión, sin ninguno nuevo abierto.

La capacidad `obs` crea y destruye fuentes, s127: siete verbos nuevos y obs-websocket fuera del
árbol. Detalle en History. Sigue sin contestar la otra mitad de la pregunta de s104: si lo escrito
basta para no re-derivar el CDP cada sesión.

El desfase entre el audio de una cue de vídeo y el de una de audio, s128: **0 muestras**, deriva 0,
y el audio de una cue de vídeo vuelve a nivel unidad. Hueco declarado en s123, cerrado con
instrumento propio y con criterio en la suite. Números en `docs/archive/poc-resultados.md`, decimotercera
tanda.

La ventaja de un bloque en el ancla, s128: **descartada con número**, no aparcada. El coste que la
bloqueaba desde s121 está medido y es mayor que el beneficio. Sigue viva la pregunta de qué otra
cosa quita el búfer, ahora con la atribución arreglada.

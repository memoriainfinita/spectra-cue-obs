# Reproducción y transporte

## GO y el cabezal

El **cabezal** marca la cue en espera, la que disparará el próximo GO.

- **GO** dispara la cue del cabezal y lo pasa a la siguiente.
- **Seleccionar cue anterior / siguiente** (o hacer clic en una fila, o las teclas **↑** /
  **↓** con el foco en el panel) mueve el cabezal sin disparar.

El modo **Continuar** de una cue (ver [Trabajar con cues](04-working-with-cues.md)) puede
enlazar la siguiente automáticamente, así que un solo GO puede lanzar una secuencia
entera.

## Disparar fuera de orden

No hace falta seguir el orden de la lista:

- **Reproducir** una cue desde su fila la dispara fuera de orden, respetando su redisparo.
- Dispara cues desde los **botones de acción** (con un clic o una tecla). Ver
  [Botones de acción](08-action-buttons.md).
- Dispara cues desde controles **MIDI u OSC** asignados. Ver
  [Control externo](09-external-control.md).

## Controles de una cue y de todo el transporte

Los controles de una cue solo actúan sobre sus propias instancias activas:

- En la **fila** de la cue: **Reproducir** (la dispara fuera de orden), **Pausa** mientras
  está en marcha, y **Parar**.
- En **Cues activas**, para cada cue en marcha: **Pausa** / **Reanudar**, **Devamp** (sale
  del bucle y deja sonar el final; aparece mientras está en bucle), **Parar** y una barra
  de progreso que puedes arrastrar.

Todo el transporte: **Pausa** / **Reanudar** afectan a todo lo que suena; **PANIC** lo
funde todo y lo para, en el tiempo fijado en **Ajustes → General** (medio segundo por
defecto). Un segundo PANIC durante el fundido corta en seco.

## Cues activas

La pestaña **Cues activas** de la barra lateral enumera todo lo que está sonando, anidado
bajo sus grupos, y marca las cues que están en bucle. Tiene **Pausar todo**, **Reanudar
todo** y **Parar todo**.

## La línea de tiempo y empezar desde un punto

- La pestaña **Línea de tiempo** (en grupos con ese modo) muestra las hijas del grupo sobre
  una regla de tiempo; puedes recorrerla y saltar a un punto.
- **Empezar desde un punto**: mueve la posición de una cue mientras está parada y, la
  próxima vez que se dispare, empezará desde ahí.

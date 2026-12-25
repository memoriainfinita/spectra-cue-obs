# Botones de acción

Los botones de acción son una rejilla de pads para disparar cues fuera de orden, con un
clic o con una tecla. Están en el panel **Botones**, que se puede ocultar.

## Los sets de botones y la rejilla

Un show puede tener varios **sets de botones**; solo uno está activo (se gestionan y se
cambian en la pestaña **Listas y sets** de la barra lateral). Cada set es una rejilla con
un número de **Filas** y **Columnas**, que se fija en modo Editar, y puede tener varias
**páginas** (**+**, también en modo Editar, añade una).

![Una rejilla de botones de acción, cada uno con el número, el nombre y la tecla de su cue](../../images/es/buttons.png)

## Editar y usar

El panel alterna entre **Editar** y **Usar**:

- En **Editar** organizas la rejilla: asignar, crear, mover, poner tecla y quitar botones.
- En **Usar**, un clic en un botón **dispara** su cue y un clic derecho la para.

## Dos clases de botón

- **Referencia**: apunta a una cue que ya está en una lista. Pulsar el botón dispara esa
  cue.
- **Propia**: lleva su propia cue, creada directamente en el botón (**Crear acción**), que
  no está en ninguna lista.

## Organizar los botones (modo Editar)

![La rejilla en modo Editar, con un signo más en cada celda vacía](../../images/es/buttons-edit.png)

- **Asignar**: arrastra una cue de la lista a una celda (crea un botón de Referencia).
- **Crear acción**: pulsa el **+** de una celda vacía y elige un tipo (crea un botón con
  cue Propia).
- **Mover**: arrastra un botón a otra celda; si está ocupada, se intercambian.
- **Quitar**: la **✕** del botón vacía la celda.
- **Tecla**: asigna una tecla a un botón (selecciónalo y pulsa la tecla en su inspector).
  Las teclas no se repiten dentro del set: asignar una se la quita al botón que la tuviera.
  Espacio y Escape están reservadas.

Al seleccionar un botón, el inspector muestra su cue con una sección más, que dice si es
**Referencia** o **Propia** y contiene su **Tecla** y un control para quitarlo.

# Primeros pasos

## Instalación

Spectra necesita Windows y OBS Studio 32.1.1 o posterior.

1. Descarga el instalador (`spectra-cue-obs-setup-….exe`) de la
   [página de versiones](https://github.com/memoriainfinita/spectra-cue-obs/releases).
2. Cierra OBS.
3. Ejecuta el instalador. No está firmado, así que Windows puede detenerlo con una
   ventana titulada **Windows protegió su PC**. Elige **Más información** y después el
   botón **Ejecutar de todas formas** que aparece. Si la ventana no sale, sigue con el
   paso siguiente.
4. El instalador sale en español si Windows lo está. El de la versión 0.1.0 solo está en
   inglés: **Next** es Siguiente e **Install**, Instalar. Lee la primera página, que dice
   dónde va cada cosa, y pulsa **Siguiente**.
5. Elige para qué OBS es: **el instalado** (con el instalador de OBS o desde Steam) o
   **una copia portable**.

   ![El instalador pregunta para qué OBS es: el instalado, con su carpeta, o una copia portable](../../images/es/install-which-obs.png)

   Para una copia portable, la página siguiente pide su carpeta, la que contiene `bin`
   y `data`.

   ![El instalador pide la carpeta del OBS portable](../../images/es/install-portable.png)

6. Si Spectra ya estaba instalado, avisa de que lo va a sustituir. Pulsa el botón de
   aceptar y después **Instalar**.
7. Abre OBS. Si el panel no está a la vista, ábrelo en **Paneles → Spectra Cue**.

Cada versión incluye también un zip con los mismos archivos y un `INSTALL.txt`, para
copiarlos a mano.

En `Documentos\Spectra\example-shows` se copian dos shows de ejemplo. Abre
`01-recorrido.spectra` y pulsa GO desde el principio: el nombre de cada cue dice qué hacer
y qué esperar. La versión 0.1.0 solo trae los ejemplos en inglés: ahí es
`01-tour.spectra`.

### Actualizar y desinstalar

Para actualizar, cierra OBS y ejecuta el instalador nuevo. Tus ajustes y tus shows no
se tocan.

Para desinstalarlo de un OBS instalado, usa **Aplicaciones y características** de
Windows. Un OBS portable no aparece ahí: borra las rutas que el instalador enumera en
su primera página. En los dos casos se conservan tus ajustes, tus plugins del panel y
los shows de ejemplo.

## Abrir el panel

Spectra se instala como un panel de OBS titulado **Spectra Cue**. Muéstralo u ocúltalo
desde el menú Paneles de OBS y colócalo donde quieras dentro de la ventana. Contiene
toda la interfaz de Spectra.

El panel está en inglés y en español, y sigue el idioma configurado en OBS. Los mensajes
de error del motor y lo que escriben los plugins salen en inglés.

![El panel de Spectra: barra de transporte, lista de cues, botones de acción, barra lateral e inspector](../../images/es/panel.png)

## Empezar o abrir un show

La barra de transporte, arriba, tiene los botones del show:

- **Nuevo**: empieza un show vacío. Si el actual tiene cambios sin guardar, Spectra
  pregunta antes de descartarlos.
- **Abrir**: abre un show `.spectra`. Si hay un autoguardado más reciente de ese show,
  Spectra ofrece restaurarlo (ver [Archivos y recuperación](10-files-and-recovery.md)).
- **Guardar** / **Guardar como**: guardan el show. Un show vive en su propia carpeta, y
  Guardar como la crea por ti. La primera vez que guardas un show nuevo, Guardar se
  comporta como Guardar como.

Spectra lleva la cuenta de los cambios sin guardar: la barra de transporte los indica y
las preguntas de Nuevo y Abrir evitan perderlos.

## Llevar un show

Los controles de transporte:

- **GO**: dispara la cue en espera (la que marca el cabezal) y pasa el cabezal a la
  siguiente.
- **PANIC**: lo funde todo y lo para. Dura medio segundo por defecto, y se cambia en
  **Ajustes → General**. Un segundo PANIC durante el fundido corta en seco.
- **Pausa** / **Reanudar**: pausan y reanudan todo el transporte.

También puedes disparar cues fuera de orden (con el botón Reproducir de cada una), desde
los botones de acción o desde controles MIDI u OSC asignados. Ver
[Reproducción y transporte](07-playback-and-transport.md) y
[Botones de acción](08-action-buttons.md).

## Control con el teclado

### Atajos del panel

Mientras el panel de Spectra tiene el foco:

| Tecla | Qué hace |
|-------|----------|
| **Espacio** | GO: dispara la cue en espera. |
| **Escape** | PANIC: lo funde todo; otra vez, corta en seco. |
| **↑** / **↓** | Mueven el cabezal por la lista sin disparar. |
| **Mayús+↑** / **Mayús+↓** | Amplían la selección. |
| **Ctrl+A** | Selecciona todas las cues de la lista. |
| **Ctrl+C** / **Ctrl+X** / **Ctrl+V** | Copian, cortan y pegan las cues seleccionadas. |
| **Ctrl+D** | Duplica las cues seleccionadas. |
| **Supr** | Elimina las cues seleccionadas (Spectra pregunta antes si alguna está sonando). |
| **Ctrl+Z** / **Ctrl+Mayús+Z** | Deshacer / Rehacer. |
| Cualquier carácter suelto | Dispara el botón de acción que tiene esa tecla en la página activa. Ver [Botones de acción](08-action-buttons.md). |

Se desactivan a propósito donde harían daño:

- Mientras escribes en un campo de texto.
- Mientras hay un diálogo abierto, para que Espacio no dispare un GO detrás de los
  ajustes.
- Cuando el foco está en un botón o un enlace: ahí Espacio e Intro lo pulsan, en lugar
  de lanzar la acción global.
- Mientras hay una lista desplegable abierta: ahí las flechas la recorren, Intro elige y
  Escape la cierra sin elegir.

Mantener una tecla pulsada no repite la acción.

### Sin ratón

Con **Tab** se llega a todos los controles, y con **Intro** o **Espacio** se pulsan.
Además:

| En | Teclas |
|----|--------|
| Un tipo de cue de la paleta | **Intro** añade una cue de ese tipo. |
| Una lista o un set de botones | **Intro** lo activa y **F2** lo renombra. |
| El borde de un panel | Las flechas cambian su tamaño. |
| Una barra de progreso de Cues activas, o la de Deformar | **←** / **→** mueven la posición; **Inicio** va al principio. |
| Una esquina de Deformar | Las flechas la mueven un 1 %, y con **Mayús** un 10 %. |

La cue en espera se anuncia a los lectores de pantalla cada vez que cambia. Dos cosas
siguen necesitando ratón: dibujar en el editor de forma de onda (recorte, región de
bucle y puntos de automatización) y mover bloques en la línea de tiempo. Los recortes,
los fundidos y las pre-esperas se pueden escribir en el inspector; los puntos de
automatización y la región de bucle, no.

### Atajos de OBS

Spectra registra también cinco atajos en OBS. **No traen tecla asignada**: ponla en
Ajustes → Atajos de OBS.

- **Spectra: GO**
- **Spectra: PANIC**
- **Spectra: PAUSA (alternar)**
- **Spectra: Seleccionar cue anterior**
- **Spectra: Seleccionar cue siguiente**

Como son atajos de OBS, funcionan aunque el panel de Spectra no tenga el foco. Esa es la
diferencia importante: los atajos del panel sí lo necesitan.

## Acceso por red

El panel se sirve en este equipo y también se puede abrir desde otro dispositivo de la
misma red, en un navegador. No hay aplicación aparte. Abre **Ajustes** en la barra de
transporte y elige **Red**, en el bloque **Aplicación**:

- Muestra **una** dirección: la de este equipo para el resto de la red. A menudo un
  equipo tiene varias (una VPN, una máquina virtual, WSL) y solo una es accesible desde
  los demás.
- Si esa no funciona, **Otras direcciones de este equipo** enumera el resto.
- **Copiar** la pone en el portapapeles. Si el navegador se niega, como hacen algunos en
  una conexión sin cifrar, el panel lo dice en lugar de dar la copia por hecha:
  selecciona la dirección y cópiala a mano.
- **Puerto** fija el puerto de red. Después de cambiarlo, **reinicia OBS para aplicarlo**
  (el panel muestra «Guardado. Reinicia OBS para aplicarlo.»).
- **Puerto de entrada OSC** fija dónde se recibe el OSC, también después de reiniciar.

![Ajustes, Red: la dirección para abrir desde otro dispositivo, el puerto y el puerto de entrada OSC](../../images/es/settings-network.png)

No hay contraseña: cualquiera que abra esa dirección en la misma red puede manejar el
show. Usa una red que controles. Abrir y guardar shows, elegir archivos, activar plugins
y cambiar los ajustes de la aplicación quedan reservados al panel dentro de OBS.

Un panel que se queda abierto en otro navegador cuando **se reinicia OBS** deja de
funcionar: su sesión terminó con la anterior. La barra de transporte dice *«Esta pestaña
es de una sesión anterior»* y ofrece **Recargar**, que lo recupera. Es distinto de
**«Reconectando…»**, que significa que OBS o la red no responden y el panel espera a que
vuelvan solos.

La interfaz de control que hay detrás está documentada en
[`control-api.md`](../../control-api.md) (en inglés).
